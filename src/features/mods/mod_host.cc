#include "features/mods/mod_host.h"
#include "features/constants/constants.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <shlobj.h>
#include <shellapi.h>
#include <sstream>
#include <utility>

namespace chu::mods {
namespace {
Path profilePath(const Path& home, const Path& root) {
  const auto id = utf8(lower(root.wstring()));
  return home / L"mods" / (wide(sha(Bytes(id.begin(), id.end()))) + L".json");
}
void ensure(bool yes, const wchar_t* message) {
  if (!yes) fail(message);
}
void checkRead(const std::stop_token& stop) {
  if (stop.stop_requested()) fail(L"已取消读取模组设置。");
}
Profile parse(const Path& path) {
  if (!fs::exists(path)) return {};
  const auto obj =
      QJsonDocument::fromJson(QByteArray::fromStdString(readText(path, 8192)))
          .object();
  ensure(obj["version"].toInt() == 1 && obj["enabled"].isBool(),
         L"运行时模组配置无效，未启用。");
  Profile p;
  p.enabled = obj["enabled"].toBool();
  for (unsigned i = 0; i < TrackCount; ++i)
    p.offsets.delta[i] = obj[modules[i].id].toInt(maxDeltaTenths + 1);
  ensure(p.offsets.valid(), L"运行时模组配置超出范围，未启用。");
  return p;
}
Path selectedScript(const Path& launcher) {
  if (lower(launcher.extension()) != L".lnk") return launcher;
  IShellLinkW* linkObject = nullptr;
  ensure(
      SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                 IID_PPV_ARGS(&linkObject))),
      L"无法识别启动快捷方式。");
  IPersistFile* persisted = nullptr;
  wchar_t target[MAX_PATH]{}, args[MAX_PATH]{};
  bool valid =
      SUCCEEDED(linkObject->QueryInterface(IID_PPV_ARGS(&persisted))) &&
      SUCCEEDED(persisted->Load(launcher.c_str(), STGM_READ)) &&
      SUCCEEDED(linkObject->GetPath(target, MAX_PATH, nullptr, SLGP_RAWPATH)) &&
      SUCCEEDED(linkObject->GetArguments(args, MAX_PATH)) && !args[0] &&
      target[0];
  if (persisted) persisted->Release();
  linkObject->Release();
  ensure(valid,
         L"请在机台设置中选择游戏目录的 start.bat 或直接指向它的快捷方式。");
  return target;
}
Bytes bundledRuntime() {
  auto image = GetModuleHandleW(nullptr);
  auto info = FindResourceW(image, MAKEINTRESOURCEW(103), RT_RCDATA);
  auto resource = info ? LoadResource(image, info) : nullptr;
  auto bytesPtr =
      resource ? static_cast<const uint8_t*>(LockResource(resource)) : nullptr;
  auto size = info ? SizeofResource(image, info) : 0u;
  ensure(bytesPtr && size > 1024 && bytesPtr[0] == 'M' && bytesPtr[1] == 'Z',
         L"当前版本没有可用的 32 位运行时组件。");
  return Bytes(bytesPtr, bytesPtr + size);
}
void place(const Path& file, const Bytes& data) {
  ensure(!link(file), L"运行时目录不接受重定向文件。");
  if (!fs::exists(file)) write(file, data);
  ensure(read(file) == data, L"本地运行组件校验失败，请检查工具目录。");
}
S sessionScript(const Game& g, const Path& path) {
  ensure(lower(path.lexically_normal().wstring()) ==
                 lower((g.bin / L"start.bat").wstring()) &&
             !link(path),
         L"运行时模组仅支持游戏 bin 目录内的 start.bat。");
  auto raw = read(path, 65536);
  ensure(sha(raw) ==
             "f0f26e6a1e22712e09ffee516fc84387b8ed53a37b9dc4e3a03ae02e46f12c9e",
         L"启动脚本与已验证的版本不一致，已取消模组启动。关闭运行时偏移可沿用原"
         L"启动项。");
  const auto base = g.bin.wstring();
  ensure(base.find_first_of(L"%!^\"\r\n") == W::npos &&
             std::all_of(base.begin(), base.end(),
                         [](wchar_t c) { return c >= 32 && c <= 126; }),
         L"此启动脚本仅支持不含命令变量或特殊字符的英文目录。");
  // Extend only the approved MATE launcher's existing mod list. Keep the
  // original immutable.
  S source(raw.begin(), raw.end());
  std::istringstream lines(source);
  S output;
  unsigned entries = 0, roots = 0;
  for (S line; std::getline(lines, line);) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (trim(line) == "pushd %~dp0") {
      line = "pushd \"" + utf8(base) + "\" || exit /b 1";
      ++roots;
    }
    if (trim(line) == "chusanApp.exe")
      continue;  // do not start a second, unmodified instance
    const auto last = line.rfind(" chusanApp.exe");
    if (last != S::npos && line.find("chusanhook.dll") != S::npos) {
      line.insert(last, " -k \"%~dp0CHURuntime.dll\"");
      ++entries;
    }
    output += line + "\r\n";
  }
  ensure(entries == 2 && roots == 1, L"无法识别游戏启动项的模组参数。");
  return output;
}
}  // namespace

Host::~Host() {
  unload();
  release();
}
void Host::unload() { overlay.reset(); }
void Host::release() {
  if (state) UnmapViewOfFile(state);
  if (mapping) CloseHandle(mapping);
  state = nullptr;
  mapping = nullptr;
}
HostSnapshot Host::readSnapshot(const Path& home, const Game& game,
                                bool compatible, std::stop_token stop) {
  checkRead(stop);
  HostSnapshot snapshot;
  snapshot.root = game.root;
  snapshot.local = home;
  snapshot.settings = profilePath(home, game.root);
  try {
    const auto file = home / L"chart-constants.txt";
    snapshot.showConstants =
        compatible && fs::exists(file) &&
        trim(readText(file, 4096)) == utf8(game.root.wstring());
  } catch (const std::exception&) {
  }
  checkRead(stop);
  try {
    snapshot.saved = parse(snapshot.settings);
    ensure(compatible, L"主程序版本不匹配。");
    inspect(game, snapshot.saved.offsets, stop);
  } catch (const std::exception& ex) {
    snapshot.problem = wide(ex.what());
  }
  checkRead(stop);
  return snapshot;
}
void Host::applySnapshot(const Game& game, const Catalog& catalog,
                         HostSnapshot snapshot) {
  ensure(snapshot.root == game.root, L"模组设置与当前游戏不匹配，请刷新。");
  unload();
  if (root != game.root) release();
  root = std::move(snapshot.root);
  local = std::move(snapshot.local);
  settings = std::move(snapshot.settings);
  saved = snapshot.saved;
  problem = std::move(snapshot.problem);
  if (snapshot.showConstants) {
    try {
      constants(game, catalog, true, false);
    } catch (const std::exception&) {
    }
  }
}
void Host::load(const Path& home, const Game& game, const Catalog& catalog,
                bool compatible) {
  applySnapshot(game, catalog, readSnapshot(home, game, compatible));
}
void Host::constants(const Game& game, const Catalog& catalog, bool enabled,
                     bool persist) {
  auto next = enabled ? chu::constants::monitor(game, catalog) : nullptr;
  if (persist)
    saveText(local / L"chart-constants.txt",
             enabled ? utf8(game.root.wstring()) : "");
  overlay = std::move(next);
}
void Host::save(const Profile& next) {
  ensure(next.offsets.valid(), L"本机补偿须在 −10.0 至 +10.0 之间。");
  ensure(!next.enabled || next.offsets.active(), L"请先设置非零偏移。");
  if (next.active() && !problem.empty()) fail(problem);
  QJsonObject obj{{"version", 1}, {"enabled", next.enabled}};
  for (unsigned i = 0; i < TrackCount; ++i)
    obj[modules[i].id] = next.offsets.delta[i];
  ensure(!link(local) && !link(settings.parent_path()) && !link(settings),
         L"不接受重定向的配置目录。");
  saveText(settings, QJsonDocument(obj).toJson().toStdString());
  saved = next;
}
Session Host::inspect(const Game& game, const Options& opt,
                      std::stop_token stop) {
  checkRead(stop);
  ensure(game.version == "2.50.00" && opt.valid(),
         L"仅支持 MATE 2.50.00 的原版玩家选项表。");
  Session s{};
  s.version = protocol;
  s.options = opt;
  auto app = game.bin / appName;
  ensure((game.root / L"data" / L"db" / modules[Judge].table).wstring().size() <
             MAX_PATH,
         L"游戏路径过长。");
  wcscpy_s(s.executable, app.c_str());
  auto dir = game.root / L"data" / L"db";
  ensure(!link(game.root) && !link(game.bin) && !link(dir.parent_path()) &&
             !link(dir) && !link(app),
         L"不接受重定向的游戏路径。");
  for (unsigned i = 0; i < TrackCount; ++i) {
    checkRead(stop);
    auto path = dir / modules[i].table;
    Table t;
    BY_HANDLE_FILE_INFORMATION info{};
    DWORD got = 0;
    auto f = CreateFileW(
        path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    ensure(f != INVALID_HANDLE_VALUE, L"找不到可用的 A/B 玩家选项表。");
    bool ok = GetFileInformationByHandle(f, &info) &&
              !(info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
              ReadFile(f, t.original, bytes, &got, nullptr) && got == bytes;
    CloseHandle(f);
    s.ids[i] = {info.dwVolumeSerialNumber, info.nFileIndexHigh,
                info.nFileIndexLow};
    ensure(ok && s.ids[i].matches(info) && t.decode(opt.delta[i]),
           L"选项表内容与 MATE 原版不一致。");
  }
  ensure(memcmp(&s.ids[0], &s.ids[1], sizeof(FileId)) != 0,
         L"A/B 选项表指向同一文件。");
  return s;
}
LaunchPlan Host::prepare(const Game& game, const Path& launcher) const {
  ensure(game.root == root && saved.active(), L"运行时配置与当前游戏不匹配。");
  if (!problem.empty()) fail(problem);
  ensure(Mod(game, true).valid(), L"主程序已改变，请刷新后重新检查。");
  auto session = inspect(game, saved.offsets);
  auto script = sessionScript(game, selectedScript(launcher));
  auto dll = bundledRuntime();
  const auto cache = local / L"runtime";
  const auto dir = cache / (wide(sha(dll)).substr(0, 16) + L"-" +
                            settings.stem().wstring().substr(0, 12));
  ensure(!link(local) && !link(cache) && !link(dir),
         L"不能在重定向目录中准备启动组件。");
  fs::create_directories(dir);
  place(dir / L"CHURuntime.dll", dll);
  auto batch =
      dir /
      (L"run-" + wide(sha(Bytes(script.begin(), script.end()))).substr(0, 10) +
       L".cmd");
  place(batch, Bytes(script.begin(), script.end()));
  return {batch, session};
}
void Host::start(HWND window, const Game& game, const Path& launcher) {
  if (!saved.active()) {
    launch(window, game, launcher);
    return;
  }
  ensure(!running(), L"请先结束正在运行的游戏。");
  Game fresh(game.root);
  checkLaunchSettings(Ini{game.original}, fresh.ini);
  auto plan = prepare(fresh, launcher);
  release();
  mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0,
                               sizeof(Session), channel);
  if (!mapping || GetLastError() == ERROR_ALREADY_EXISTS) {
    release();
    fail(L"已有运行时会话，请关闭其他实例后再试。");
  }
  state = static_cast<Session*>(
      MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, sizeof(Session)));
  if (!state) {
    release();
    fail(L"无法创建本次启动的共享配置。");
  }
  *state = plan.prepared;
  startedAt = GetTickCount64();
  try {
    launch(window, game, plan.script);
  } catch (...) {
    release();
    throw;
  }
}
W Host::status() const {
  if (!state) return saved.active() ? L"等待从工具启动" : L"未启用";
  if (state->connected < 0 || state->fault) return L"上次启动检测到不兼容";
  if (!state->connected)
    return GetTickCount64() - startedAt > 90000
               ? L"未收到运行时连接，请检查启动项"
               : L"等待运行时连接";
  W result;
  for (unsigned i = 0; i < TrackCount; ++i)
    if (state->options.delta[i]) {
      if (!result.empty()) result += L"  ·  ";
      result += i == Play ? L"A " : L"B ";
      result += state->observed[i] == -1 && state->tail[i] == 511 ? L"已读取"
                                                                  : L"未读全";
    }
  return L"最近启动  " + result;
}
}  // namespace chu::mods
