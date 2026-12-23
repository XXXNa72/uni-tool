#include "features/unlock/unlock.h"
#include <QXmlStreamReader>
#include <set>
#include <string_view>

namespace chu::unlock {
const std::array<Rule, 9>& rules() {
  static const std::array<Rule, 9> list{{
      {L"乐曲", L"Music", L"firstLock", false},
      {L"活动", L"Event", L"alwaysOpen", true},
      {L"角色", L"Chara", L"defaultHave", true},
      {L"名牌", L"NamePlate", L"defaultHave", true},
      {L"头像配件", L"AvatarAccessory", L"defaultHave", true},
      {L"称号", L"Trophy", L"defaultHave", true},
      {L"地图图标", L"MapIcon", L"defaultHave", true},
      {L"系统语音", L"SystemVoice", L"defaultHave", true},
      {L"舞台", L"Stage", L"defaultHave", true},
  }};
  return list;
}

namespace {
constexpr size_t maxXml = 1024 * 1024;
struct Asset {
  W pack, digits;
  size_t kind;
};
bool validPack(const W& pack) {
  return pack.size() == 4 && pack[0] == 'A' &&
         pack.find_first_not_of(L"ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789") ==
             W::npos;
}
bool validIdPart(const W& digits) {
  return digits.size() >= 4 && digits.size() <= 8 &&
         digits.find_first_not_of(L"0123456789") == W::npos;
}
std::optional<Asset> decode(const W& key) {
  if (key.size() < 26 || key.size() > 40 || key.compare(0, 7, L"unlock_") ||
      key[11] != '_' || key.compare(key.size() - 4, 4, L".xml"))
    return {};
  const auto sep = key.find('_', 12);
  if (sep == W::npos) return {};
  auto pack = key.substr(7, 4),
       digits = key.substr(sep + 1, key.size() - sep - 5);
  if (!validPack(pack) || !validIdPart(digits)) return {};
  for (size_t i = 0; i < rules().size(); ++i)
    if (key.compare(12, sep - 12, rules()[i].type) == 0)
      return Asset{pack, digits, i};
  return {};
}
W group(size_t kind) {
  W name = rules()[kind].type;
  name.front() = wchar_t(name.front() - L'A' + L'a');
  return name;
}
bool redirected(Path p) {
  while (!p.empty() && p != p.root_path()) {
    if (link(p)) return true;
    p = p.parent_path();
  }
  return false;
}
Path resolve(const Game& game, const Asset& a) {
  const auto base = a.pack == L"A000" ? game.base : game.options / a.pack;
  const auto dir = group(a.kind);
  const auto p =
      (base / dir / (dir + a.digits) / (rules()[a.kind].type + L".xml"))
          .lexically_normal();
  if (redirected(p)) fail(L"资源路径含链接，已停止操作。");
  return p;
}

// Locate the Nth opening element in the original UTF-8, without relying on
// character offsets after XML newline normalization or UTF-16 conversion.
using View = std::string_view;
size_t opening(View raw, size_t ordinal) {
  size_t pos = 0;
  while ((pos = raw.find('<', pos)) != View::npos) {
    auto s = raw.substr(pos);
    View end;
    if (s.substr(0, 4) == "<!--")
      end = "-->";
    else if (s.substr(0, 9) == "<![CDATA[")
      end = "]]>";
    else if (s.substr(0, 2) == "<?")
      end = "?>";
    else {
      if (s.substr(0, 2) != "</" && --ordinal == 0) return pos;
      ++pos;
      continue;
    }
    pos = raw.find(end, pos);
    if (pos == View::npos) break;
    pos += end.size();
  }
  return View::npos;
}
struct Field {
  size_t pos;
  bool value;
  Bytes flip(const Bytes& bytes) const {
    const View replacement = value ? "false" : "true";
    Bytes out(bytes.begin(), bytes.begin() + pos);
    out.insert(out.end(), replacement.begin(), replacement.end());
    out.insert(out.end(), bytes.begin() + pos + (value ? 4 : 5), bytes.end());
    return out;
  }
};
std::optional<Field> inspect(const Rule& rule, const Bytes& bytes) {
  if (bytes.empty() || bytes.size() > maxXml) return {};
  View raw(reinterpret_cast<const char*>(bytes.data()), bytes.size());
  QXmlStreamReader xml(
      QByteArray::fromRawData(raw.data(), qsizetype(raw.size())));
  const auto root = QString::fromStdWString(rule.type + L"Data"),
             tag = QString::fromStdWString(rule.tag);
  int depth = 0;
  size_t count = 0, target = 0;
  while (!xml.atEnd()) {
    xml.readNext();
    if (xml.isDTD() ||
        (xml.isStartDocument() && !xml.documentEncoding().isEmpty() &&
         xml.documentEncoding().compare(u"utf-8", Qt::CaseInsensitive) != 0))
      return {};
    if (xml.isStartElement()) {
      ++count;
      if (++depth > 64 || (depth == 1 && (xml.qualifiedName() != root ||
                                          !xml.namespaceUri().isEmpty())))
        return {};
      if (depth == 2 && xml.qualifiedName() == tag) {
        if (target || !xml.namespaceUri().isEmpty() ||
            !xml.attributes().isEmpty())
          return {};
        target = count;
      }
    } else if (xml.isEndElement()) {
      --depth;
    }
  }
  if (xml.hasError() || !target) return {};
  const auto pos = opening(raw, target);
  const auto start = "<" + utf8(rule.tag);
  if (pos == View::npos || raw.substr(pos, start.size()) != start) return {};
  const auto bracket = raw.find_first_not_of(" \t\r\n", pos + start.size());
  if (bracket == View::npos || raw[bracket] != '>') return {};
  const auto value = raw.find_first_not_of(" \t\r\n", bracket + 1);
  if (value == View::npos) return {};
  const bool yes = raw.substr(value, 4) == "true";
  if (!yes && raw.substr(value, 5) != "false") return {};
  const auto close = raw.find_first_not_of(" \t\r\n", value + (yes ? 4 : 5));
  if (close == View::npos || raw.substr(close, 2) != "</") return {};
  return Field{value, yes};
}
}  // namespace

bool isKey(const W& key) { return decode(key).has_value(); }
Path path(const Game& game, const W& key) {
  const auto a = decode(key);
  if (!a) fail(L"资源标识无效。");
  return resolve(game, *a);
}
void verify(const W& key, const Bytes& before, const Bytes& after) {
  const auto a = decode(key);
  const auto f = a ? inspect(rules()[a->kind], before) : std::nullopt;
  if (!f || f->flip(before) != after || after.size() > maxXml)
    fail(key + L" 的变更超出资源解锁范围。");
}

Inventory scan(const Game& game, const W& pack,
               std::function<void(size_t, size_t)> progress,
               std::stop_token stop) {
  if (stop.stop_requested()) return {};
  Inventory result;
  auto dirs = [](const Path& p) {
    std::error_code ec;
    if (redirected(p)) return fs::directory_iterator{};
    return fs::directory_iterator(
        p, fs::directory_options::skip_permission_denied, ec);
  };
  std::map<W, Path> packs{{L"A000", game.base}};
  for (const auto& dir : dirs(game.options)) {
    if (stop.stop_requested()) return {};
    auto name = dir.path().filename().wstring();
    for (auto& c : name)
      if (c >= 'a' && c <= 'z') c = wchar_t(c - 'a' + 'A');
    if (validPack(name) && name != L"A000" && !link(dir.path()) &&
        dir.is_directory())
      packs.emplace(name, dir.path());
  }
  std::vector<Asset> files;
  for (const auto& [name, folder] : packs) {
    if (!pack.empty() && pack != name) continue;
    for (size_t i = 0; i < rules().size(); ++i) {
      if (stop.stop_requested()) return {};
      const auto prefix = group(i);
      for (const auto& sub : dirs(folder / prefix)) {
        if (stop.stop_requested()) return {};
        const auto stem = sub.path().filename().wstring();
        if (stem.size() <= prefix.size() ||
            lower(stem.substr(0, prefix.size())) != lower(prefix) ||
            !validIdPart(stem.substr(prefix.size())))
          continue;
        files.push_back({name, stem.substr(prefix.size()), i});
      }
    }
  }
  if (progress) progress(0, files.size());
  size_t done = 0;
  for (const auto& a : files) {
    if (stop.stop_requested()) return {};
    const auto& rule = rules()[a.kind];
    auto skip = [&] {
      ++result.skipped[a.kind];
      ++result.skippedByPack[a.pack][a.kind];
    };
    try {
      auto b = read(resolve(game, a), maxXml);
      if (auto f = inspect(rule, b)) {
        auto key =
            L"unlock_" + a.pack + L"_" + rule.type + L"_" + a.digits + L".xml";
        result.entries.push_back(
            {key, a.pack, a.kind, f->value == rule.openValue, sha(b)});
      } else {
        skip();
      }
    } catch (const std::runtime_error&) {
      skip();
    }
    ++done;
    if (progress && (done == files.size() || done % 64 == 0))
      progress(done, files.size());
  }
  if (stop.stop_requested()) return {};
  return result;
}

std::vector<Change> plan(const Game& game, const std::vector<Entry>& selected,
                         bool open) {
  std::vector<Change> out;
  std::set<W> seen;
  for (const auto& e : selected) {
    const auto a = decode(e.key);
    if (!a || a->kind != e.kind || a->pack != e.pack ||
        !seen.insert(e.key).second)
      fail(L"资源标识无效或重复，请重新扫描。");
    if (e.open == open || (!open && a->pack == L"A000")) continue;
    const auto b = read(resolve(game, *a), maxXml);
    const auto& rule = rules()[a->kind];
    const auto f = inspect(rule, b);
    if (sha(b) != e.hash || !f || (f->value == rule.openValue) != e.open)
      fail(e.key + L" 已发生变化，请重新扫描。");
    out.push_back({e.key, e.hash, f->flip(b)});
  }
  return out;
}
}  // namespace chu::unlock
