#include <winsock2.h>
#include <ws2tcpip.h>
#include "core/core.h"
#include <cctype>
#include <sstream>

namespace chu {
static bool asciiAlnum(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
         (c >= '0' && c <= '9');
}
bool validId(const S& s) {
  return s.size() == 16 && s[4] == '-' &&
         std::all_of(s.begin(), s.begin() + 4, asciiAlnum) &&
         std::all_of(s.begin() + 5, s.end(), asciiAlnum);
}
// Check syntax only. Editing a configuration never contacts the host.
bool validAddress(const S& address) {
  if (address.empty() || address.size() > 254 || address.find('\0') != S::npos)
    return false;
  IN6_ADDR ipv6{};
  if (address.find(':') != S::npos)
    return InetPtonA(AF_INET6, address.c_str(), &ipv6) == 1;
  if (address.find_first_not_of("0123456789.") == S::npos) {
    IN_ADDR ipv4{};
    return InetPtonA(AF_INET, address.c_str(), &ipv4) == 1;
  }
  auto size = address.size() - (address.back() == '.' ? 1 : 0);
  if (!size || size > 253 || address[size - 1] == '.') return false;
  for (size_t begin = 0; begin < size;) {
    size_t end = std::min(size, address.find('.', begin));
    if (end == begin || end - begin > 63 || !asciiAlnum(address[begin]) ||
        !asciiAlnum(address[end - 1]))
      return false;
    for (auto i = begin; i < end; ++i)
      if (!asciiAlnum(address[i]) && address[i] != '-') return false;
    begin = end + 1;
  }
  return true;
}
W masked(const S& s) {
  return s.size() >= 12
             ? wide(s.substr(0, 4)) + L"-•••••••" + wide(s.substr(s.size() - 4))
             : L"未配置";
}

namespace {
struct Field {
  size_t begin = S::npos, end = 0, line = 0, insert = S::npos;
};
bool eq(const S& a, const S& b) { return _stricmp(a.c_str(), b.c_str()) == 0; }
Field locate(const S& s, const S& sec, const S& key) {
  Field r;
  bool active = false, seen = false;
  for (size_t i = s.compare(0, 3, "\xef\xbb\xbf") == 0 ? 3 : 0; i < s.size();) {
    auto e = s.find('\n', i);
    if (e == S::npos) e = s.size();
    auto end = std::min(e, s.find_first_of(";#\r", i));
    S row = trim(s.substr(i, end - i));
    if (!row.empty() && row.front() == '[' && row.back() == ']') {
      if (active) r.insert = i;
      active = eq(trim(row.substr(1, row.size() - 2)), sec);
      if (active && seen) fail(L"配置节重复 [" + wide(sec) + L"]");
      seen |= active;
    } else if (active) {
      auto pos = s.find('=', i);
      if (pos < end && eq(trim(s.substr(i, pos - i)), key)) {
        if (r.begin != S::npos)
          fail(L"配置项重复 [" + wide(sec) + L"] " + wide(key));
        r.line = i;
        r.begin = pos + 1;
        r.end = end;
        while (r.begin < end && (s[r.begin] == ' ' || s[r.begin] == '\t'))
          ++r.begin;
        while (r.end > r.begin && (s[r.end - 1] == ' ' || s[r.end - 1] == '\t'))
          --r.end;
      }
    }
    i = e + 1;
  }
  if (active) r.insert = s.size();
  return r;
}
}  // namespace
S Ini::get(const S& sec, const S& key, const S& def) const {
  auto f = locate(text, sec, key);
  return f.begin == S::npos ? def : text.substr(f.begin, f.end - f.begin);
}
void Ini::set(const S& sec, const S& key, const S& val) {
  if (val.find_first_of("\r\n;#") != S::npos || val.find('\0') != S::npos)
    fail(L"配置项含有无效字符");
  auto f = locate(text, sec, key);
  if (f.begin != S::npos) {
    text.replace(f.begin, f.end - f.begin, val);
    return;
  }
  S eol = text.find("\r\n") == S::npos ? "\n" : "\r\n";
  S line = key + " = " + val + eol;
  if (f.insert == S::npos) {
    f.insert = text.size();
    line = "[" + sec + "]" + eol + line;
  }
  if (f.insert && text[f.insert - 1] != '\n') line = eol + line;
  text.insert(f.insert, line);
}
ServerSettings Ini::server() const {
  return {get("dns", "default"), get("keychip", "id")};
}
Ini Ini::withServer(const ServerSettings& values, bool syncAime) const {
  const auto old = server();
  Ini result = *this;
  if (values == old) return result;
  if (!validAddress(values.address))
    fail(L"请填写服务器域名或 IP 地址，不含协议、端口或路径。");
  if (!validId(values.id))
    fail(L"机台号应为 4 位字母或数字、连字符和 11 位字母或数字。");
  if (values.address != old.address) {
    result.set("dns", "default", values.address);
    // Keep the old override as a comment so the user can recover it manually.
    if (syncAime && !eq(values.address, old.address) &&
        !get("dns", "aimeDB").empty()) {
      auto f = locate(result.text, "dns", "aimeDB");
      if (f.begin != S::npos) result.text.insert(f.line, "; ");
    }
  }
  if (values.id != old.id) result.set("keychip", "id", values.id);
  return result;
}
ControllerDriver planDriver(const Game& game, const Path& source) {
  const auto file = source.filename();
  if (lower(file.extension()) != L".dll" ||
      file.wstring().find_first_of(L";#:\r\n") != W::npos)
    fail(L"请选择控制器驱动文件，文件名中不能有分号或井号。");
  const auto hash = sha(read(source));
  // Different controllers often ship with the same DLL name. Reuse an
  // identical copy, otherwise reserve a new name without touching either file.
  for (int n = 1; n <= 1000; ++n) {
    const auto name = n == 1 ? file.wstring()
                             : file.stem().wstring() + L"-" + to_wstring(n) +
                                   file.extension().wstring();
    const auto target = game.bin / name;
    if (link(target)) continue;
    if (!fs::exists(target)) return {source, name, hash, true};
    if (fs::is_regular_file(target) && sha(read(target)) == hash)
      return {target, name, hash, false};
  }
  fail(L"同名文件太多，请给驱动文件换个名字后重试。");
}
Game::Game(Path p) {
  p = fs::absolute(p).lexically_normal();
  if (p.filename().empty()) p = p.parent_path();
  root = lower(p.filename()) == L"bin" ? p.parent_path() : p;
  bin = root / L"bin";
  const auto config = bin / iniName;
  std::error_code ec;
  if (!fs::exists(config, ec) && !ec) throw GameNotFound();
  original = readText(config);
  if (original.empty() || original.find('\0') != S::npos)
    fail(L"segatools.ini 为空或编码不受支持。");
  ini.text = original;
  Path opt = wide(ini.get("vfs", "option", "option"));
  options = opt.is_absolute() ? opt : bin / opt;
  base = root / L"data" / L"A000";
  screens = bin / L"screenshots";
  version = ini.get("packinfo", "version", "未知");
  version = version.substr(0, version.find('-'));
  if (fs::exists(bin / L"project.conf")) {
    Ini info{readText(bin / L"project.conf")};
    auto v = info.get("Version", "VerRelease");
    if (v.size() == 1) v = "0" + v;
    version = info.get("Version", "VerMajor") + "." +
              info.get("Version", "VerMinor") + "." + v;
  }
  (void)ini.get("dns", "default");
  (void)ini.get("dns", "aimeDB");
  (void)ini.get("keychip", "id");
}
}  // namespace chu
