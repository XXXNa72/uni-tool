#include "core/core.h"
#include "core/io.h"
#include "features/mods/patches.h"
#include "features/audio/music_cue.h"
#include "features/unlock/unlock.h"
#include <sstream>
#include <set>

namespace chu {
// A full resource snapshot may contain tens of thousands of XML files.
static constexpr size_t manifestLimit = 32 * 1024 * 1024;
static bool supported(const W& name) {
  return name == iniName || name == appName || name == daemonName ||
         isMusicKey(name) || unlock::isKey(name);
}
static Path destination(const Game& game, const W& name) {
  if (name == iniName || name == appName || name == daemonName)
    return game.bin / name;
  if (isMusicKey(name)) return musicPath(game, name);
  if (unlock::isKey(name)) return unlock::path(game, name);
  fail(L"不支持的文件");
}
static W stamp() {
  SYSTEMTIME t{};
  GetLocalTime(&t);
  wchar_t b[64]{};
  swprintf_s(b, L"%04d-%02d-%02d  %02d-%02d-%02d", t.wYear, t.wMonth, t.wDay,
             t.wHour, t.wMinute, t.wSecond);
  return b;
}
static void replaceFile(const Path& tmp, const Path& target) {
  if (!MoveFileExW(tmp.c_str(), target.c_str(),
                   MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    ioError(L"不能替换文件，请检查占用和写入权限。", target);
}
namespace {
class BackupLock {
 public:
  explicit BackupLock(const Path& folder) {
    const auto path = folder / L"write.lock";
    if (link(path)) fail(L"请检查备份目录中的锁文件。");
    handle = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
                         FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
      fail(L"备份目录正在被使用，或没有写入权限。");
  }
  ~BackupLock() { CloseHandle(handle); }
  BackupLock(const BackupLock&) = delete;
  BackupLock& operator=(const BackupLock&) = delete;

 private:
  HANDLE handle;
};

bool redirected(Path p) {
  while (!p.empty() && p != p.root_path()) {
    if (link(p)) return true;
    p = p.parent_path();
  }
  return false;
}

// Restoration can read part of an older snapshot. Recycling moves the whole
// directory, so every entry must belong to this snapshot.
std::optional<uintmax_t> cleanupSize(const Backup& b) {
  if (b.skippedLegacyTiming || redirected(b.folder)) return {};
  const auto name = b.folder.filename().wstring();
  auto time = b.time;
  time[14] = time[17] = L'-';
  if (name.size() != 29 || name.substr(0, 21) != time + L"_" ||
      name.find_first_not_of(L"0123456789abcdefABCDEF", 21) != W::npos)
    return {};
  std::set<W> expected{L"snapshot.txt"};
  for (const auto& file : b.files) expected.insert(file.name + L".bak");
  uintmax_t total = 0;
  try {
    for (const auto& item : fs::directory_iterator(b.folder)) {
      if (!expected.erase(item.path().filename().wstring()) ||
          link(item.path()) || !item.is_regular_file())
        return {};
      total += item.file_size();
    }
  } catch (const fs::filesystem_error&) {
    return {};
  }
  if (!expected.empty()) return {};
  return total;
}
}  // namespace
void Store::apply(const W& reason, std::vector<Change> changes, bool snapshot,
                  Progress progress, const ControllerDriver* driver) const {
  if (changes.empty()) fail(L"没有待保存的更改");
  ensureGameClosed();
  const auto count = changes.size();
  auto report = [&](size_t completed) {
    if (progress) progress(completed, (snapshot ? 2 : 4) * count);
  };
  report(0);
  fs::create_directories(folder);
  if (link(folder) || link(game.bin)) fail(L"不写入重定向目录");
  BackupLock lock(folder);
  auto when = stamp(), id = uniqueId();
  auto dst = folder / (when + L"_" + id.substr(0, 8));
  std::vector<Item> files;
  files.reserve(count);
  std::set<W> names;
  std::ostringstream meta;
  meta << "CHU1\n"
       << utf8(game.root) << '\n'
       << game.version << '\n'
       << utf8(reason) << '\n'
       << utf8(when) << '\n';
  for (auto& c : changes) {
    if (!names.insert(lower(c.filename)).second) fail(L"文件名无效或重复");
    auto p = destination(game, c.filename);
    if (link(p)) fail(L"不支持链接文件。");
    auto current = read(p);
    if (sha(current) != c.expected)
      fail(c.filename + L" 已发生变化，请刷新后重试。");
    if (snapshot && current != c.data) fail(L"手动备份内容与当前文件不一致。");
    if (!snapshot && isMusicKey(c.filename))
      verifyMusicChange(c.filename, current, c.data);
    if (!snapshot && unlock::isKey(c.filename))
      unlock::verify(c.filename, current, c.data);
    files.push_back(
        {c.filename, c.expected, snapshot ? c.expected : sha(c.data)});
    meta << utf8(c.filename) << ' ' << c.expected << ' ' << files.back().after
         << '\n';
    if (!meta || std::streamoff(meta.tellp()) > std::streamoff(manifestLimit))
      fail(L"备份清单过大，请分批处理。");
    report(files.size());
  }
  if (!fs::create_directory(dst)) fail(L"无法创建独立的备份目录");
  for (size_t i = 0; i < count; ++i) {
    const auto& f = files[i];
    Path bak = dst / (f.name + L".bak");
    fs::copy_file(destination(game, f.name), bak);
    if (sha(read(bak)) != f.before) fail(L"原文件备份校验失败，已取消写入。");
    if (i + 1 < count) report(count + i + 1);
  }
  saveText(dst / L"snapshot.txt", meta.str());
  report(count * 2);
  if (snapshot) return;
  ensureGameClosed();
  std::vector<Path> temp;
  temp.reserve(count);
  struct Cleanup {
    std::vector<Path>& paths;
    ~Cleanup() {
      for (auto& p : paths) DeleteFileW(p.c_str());
    }
  } clean{temp};
  size_t done = 0;
  Path installed;
  try {
    for (size_t i = 0; i < count; ++i) {
      auto& c = changes[i];
      auto staged = destination(game, c.filename).parent_path() /
                    (L"." + id + L"." + to_wstring(i) + L".tmp");
      write(staged, c.data);
      temp.push_back(std::move(staged));
      if (sha(read(temp.back())) != files[i].after) fail(L"临时文件校验失败");
      report(count * 2 + i + 1);
    }
    changes.clear();
    if (driver) {
      ensureGameClosed();
      const auto target = game.bin / driver->name;
      if (target.parent_path() != game.bin || lower(target.extension()) != L".dll" ||
          link(game.bin) || link(target))
        fail(L"无法在游戏文件夹中保存这个驱动，请重新选择。");
      auto bytes = read(driver->copy ? driver->source : target);
      if (sha(bytes) != driver->hash)
        fail(L"驱动文件已发生变化，请重新选择。");
      if (driver->copy) {
        if (fs::exists(target))
          fail(L"游戏文件夹里出现了同名文件，请重新选择驱动。");
        write(target, bytes);  // CREATE_NEW never replaces a user's file.
        installed = target;
        if (sha(read(target)) != driver->hash)
          fail(L"驱动文件复制不完整，请重试。");
      }
    }
    for (size_t i = 0; i < files.size(); ++i) {
      ensureGameClosed();
      const auto& f = files[i];
      auto p = destination(game, f.name);
      if (link(p) || sha(read(p)) != f.before)
        fail(L"文件在操作中发生变化，已中止。");
      if (link(temp[i]) || sha(read(temp[i])) != f.after)
        fail(L"临时文件在操作中发生变化，已中止。");
      replaceFile(temp[i], p);
      ++done;
      if (sha(read(p)) != f.after) fail(L"写入校验失败");
      report(count * 3 + done);
    }
  } catch (...) {
    W bad;
    while (done) {
      size_t i = --done;
      auto& f = files[i];
      try {
        auto p = destination(game, f.name);
        if (link(p) || sha(read(p)) != f.after) fail(L"文件已变化");
        auto bak = dst / (f.name + L".bak");
        if (link(dst) || link(bak)) fail(L"备份路径已变化");
        fs::copy_file(bak, temp[i]);
        if (sha(read(temp[i])) != f.before) fail(L"还原前备份校验失败");
        replaceFile(temp[i], p);
        if (sha(read(p)) != f.before) fail(L"还原校验失败");
      } catch (...) {
        bad += f.name + L" ";
      }
    }
    if (!installed.empty()) {
      try {
        if (link(game.bin) || link(installed) ||
            sha(read(installed)) != driver->hash || !DeleteFileW(installed.c_str()))
          bad += driver->name + L" ";
      } catch (...) {
        bad += driver->name + L" ";
      }
    }
    if (!bad.empty()) fail(bad + L"需要手动还原，备份目录\n" + dst.wstring());
    throw;
  }
}
void Store::capture() const {
  std::vector<Change> files;
  for (auto& name : {iniName, appName, daemonName}) {
    auto p = game.bin / name;
    if (!fs::exists(p)) continue;
    Bytes b = read(p);
    files.push_back({name, sha(b), std::move(b)});
  }
  apply(L"手动备份", std::move(files), true);
}
std::vector<Backup> Store::list() const {
  std::vector<Backup> out;
  if (!fs::is_directory(folder)) return out;
  for (auto& it : fs::directory_iterator(
           folder, fs::directory_options::skip_permission_denied)) {
    try {
      if (!it.is_directory() || link(it.path())) continue;
      auto manifest = it.path() / L"snapshot.txt";
      if (link(manifest)) continue;
      const auto bytes = read(manifest, manifestLimit);
      std::istringstream stream(S(bytes.begin(), bytes.end()));
      auto line = [&]() {
        S s;
        std::getline(stream, s);
        return s;
      };
      if (line() != "CHU1" || lower(wide(line())) != lower(game.root)) continue;
      auto ver = line(), label = line(), time = line();
      Backup b{it.path(), wide(label), wide(time), ver, {}};
      if (b.time.size() != 20) continue;
      b.time[14] = b.time[17] = L':';
      auto validHash = [](const S& hash) {
        return hash.size() == 64 &&
               hash.find_first_not_of("0123456789abcdef") == S::npos;
      };
      S n, x, y;
      std::set<W> names;
      while (stream >> n) {
        W key = wide(n);
        if (!(stream >> x >> y) || !validHash(x) || !validHash(y) ||
            !names.insert(lower(key)).second)
          fail(L"备份清单无效");
        // Keep other entries in old mixed snapshots, without opening the timing
        // file.
        if (n == "JudgeTiming.ini") {
          b.skippedLegacyTiming = true;
          continue;
        }
        if (!supported(key)) fail(L"备份清单无效");
        b.files.push_back({std::move(key), x, y});
      }
      if (b.files.empty()) continue;
      b.cleanupBytes = cleanupSize(b);
      if (b.cleanupBytes) b.manifestHash = sha(bytes);
      out.push_back(std::move(b));
    } catch (const std::exception&) {
      continue;
    }
  }
  std::sort(out.begin(), out.end(),
            [](const auto& a, const auto& b) { return a.folder > b.folder; });
  return out;
}
size_t Store::recycle(
    const std::vector<Backup>& selected,
    const std::function<bool(const Path&)>& moveToTrash) const {
  if (selected.empty()) return 0;
  if (redirected(folder) || !fs::is_directory(folder))
    fail(L"找不到原来的备份目录，请刷新后重试。");
  BackupLock lock(folder);
  const auto current = list();
  std::map<Path, const Backup*> available;
  for (const auto& b : current)
    if (b.cleanupBytes) available.emplace(b.folder, &b);

  // Validate the entire selection before handing any folder to the shell.
  std::vector<const Backup*> checked;
  for (const auto& choice : selected) {
    const auto it = available.find(choice.folder);
    if (it == available.end() || it->second->manifestHash != choice.manifestHash ||
        it->second->cleanupBytes != choice.cleanupBytes)
      fail(L"所选备份已发生变化，请刷新后重新选择。");
    const auto& b = *it->second;
    for (const auto& file : b.files) {
      const auto path = b.folder / (file.name + L".bak");
      if (link(path) || sha(read(path)) != file.before)
        fail(L"备份文件已被修改，请先查看文件。");
    }
    checked.push_back(&b);
    available.erase(it);
  }
  size_t moved = 0;
  for (const auto* b : checked) {
    if (cleanupSize(*b) != b->cleanupBytes || !moveToTrash(b->folder)) break;
    ++moved;
  }
  return moved;
}
void Store::restore(const Backup& b, Progress progress) const {
  if (b.version != game.version || b.folder.parent_path() != folder ||
      link(b.folder))
    fail(L"备份版本或路径不匹配");
  ensureGameClosed();
  const auto count = b.files.size();
  if (progress) progress(0, count * 5);
  std::vector<Change> changes;
  changes.reserve(count);
  for (size_t i = 0; i < count; ++i) {
    const auto& f = b.files[i];
    if (!supported(f.name)) fail(L"不支持的文件");
    Path src = b.folder / (f.name + L".bak");
    if (link(src)) fail(L"不接受链接形式的备份");
    auto bytes = read(src);
    if (sha(bytes) != f.before) fail(f.name + L" 备份校验失败。");
    auto p = destination(game, f.name);
    if (link(p)) fail(L"不支持链接文件。");
    S current = sha(read(p));
    if (progress) progress(i + 1, count * 5);
    if (current == f.before) continue;
    // Refuse unrelated XML edits or content updates. apply() also checks
    // the reverse edit against the resource's allowed fields before writing.
    if (unlock::isKey(f.name) && current != f.after)
      fail(f.name + L" 自备份后已被其他程序修改，已中止恢复。");
    if (f.name == appName || f.name == daemonName)
      verifyProgramBackup(game, f.name, bytes);
    changes.push_back({f.name, current, std::move(bytes)});
  }
  if (changes.empty()) fail(L"当前文件已经与所选备份一致。");
  apply(L"恢复前自动备份", std::move(changes), false,
        [&](size_t done, size_t total) {
          if (progress) progress(count + (count * 4 * done) / total, count * 5);
        });
}
}  // namespace chu
