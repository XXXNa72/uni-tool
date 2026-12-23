#ifndef UNI_TOOL_SRC_CORE_CORE_H_
#define UNI_TOOL_SRC_CORE_CORE_H_

#include <windows.h>
#include <array>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>
#include <map>
#include <memory>
#include <algorithm>
#include <optional>
#include <functional>
#include <stop_token>

namespace chu {
namespace fs = std::filesystem;
using Path = fs::path;
using W = std::wstring;
using S = std::string;
using Bytes = std::vector<uint8_t>;
using std::to_wstring;
const W appName = L"chusanApp.exe", daemonName = L"amdaemon.exe",
        iniName = L"segatools.ini";
const Path defaultRoot = LR"(D:\CHUNITHM)";
S utf8(const W& s);
W wide(const S& s);
W lower(W s);
S trim(S s);
[[noreturn]] void fail(const W& msg);
Bytes read(const Path& p, size_t maxSize = 64000000);
S readText(const Path& p, size_t maxSize = 1024 * 1024);
void write(const Path& p, const Bytes& b);
void saveText(const Path& p, const S& s);
S sha(const Bytes& b);
bool running();
bool validId(const S& s);
bool validAddress(const S& address);
W masked(const S& s);
bool link(const Path& p);
struct ServerSettings {
  S address, id;
  bool ready() const { return validAddress(address) && validId(id); }
  bool operator==(const ServerSettings& other) const {
    return address == other.address && id == other.id;
  }
  bool operator!=(const ServerSettings& other) const {
    return !(*this == other);
  }
};
struct Ini {
  S text;
  S get(const S& sec, const S& key, const S& def = "") const;
  void set(const S& sec, const S& key, const S& val);
  ServerSettings server() const;
  Ini withServer(const ServerSettings& values, bool syncAime) const;
};
struct GameNotFound : std::runtime_error {
  GameNotFound()
      : std::runtime_error("在这里没找到游戏。请选择游戏所在的文件夹。") {}
};
struct Game {
  Path root, bin, options, base, screens;
  S version, original;
  Ini ini;
  explicit Game(Path p);
};
struct ControllerDriver {
  Path source;
  W name;
  S hash;
  bool copy;
};
ControllerDriver planDriver(const Game& game, const Path& source);
struct Span {
  size_t pos;
  Bytes off, on;
};
struct Rule {
  W label, desc;
  std::vector<Span> spans;
};
const std::vector<Rule>& rules(bool main);
struct Change {
  W filename;
  S expected;
  Bytes data;
};
struct Mod {
  bool main = false;
  W name, problem;
  S hash;
  std::vector<int> original, values;
  int oldCount = 0, count = 0;
  Mod(const Game& g, bool mainFile);
  bool valid() const { return problem.empty(); }
  bool dirty() const {
    return valid() && (original != values || oldCount != count);
  }
  int active() const {
    return valid() ? int(std::count(original.begin(), original.end(), 1)) : 0;
  }
  Change change(const Game& game) const;
  W preview() const;
};
struct Item {
  W name;
  S before, after;
};
struct Backup {
  Path folder;
  W title, time;
  S version;
  std::vector<Item> files;
  bool skippedLegacyTiming = false;
  std::optional<uintmax_t> cleanupBytes;
  S manifestHash;
};
struct Store {
  using Progress = std::function<void(size_t, size_t)>;
  Path folder;
  const Game& game;
  Store(const Path& local, const Game& g)
      : folder(local / L"backups"), game(g) {}
  void apply(const W& reason, std::vector<Change> changes,
             bool snapshot = false, Progress progress = {},
             const ControllerDriver* driver = nullptr) const;
  void capture() const;
  std::vector<Backup> list() const;
  size_t recycle(const std::vector<Backup>& selected,
                 const std::function<bool(const Path&)>& moveToTrash) const;
  void restore(const Backup& b, Progress progress = {}) const;
};
struct Song {
  int id = -1;
  int cueId = -1;
  W title, artist, genre, pack, keywords;
  Path folder, jacket;
  std::array<W, 6> levels{};
  std::array<W, 6> constants{};
  std::array<Path, 6> charts{};
  std::array<W, 6> designers{};
  const W& levelText(size_t index, bool exact) const {
    return exact && !constants.at(index).empty() ? constants[index]
                                                 : levels.at(index);
  }
};
W chartConstant(int level, int hundredths);
struct Pack {
  W name;
  Path folder;
  int songs = 0, groups = 0;
};
struct Catalog {
  std::vector<Song> songs;
  std::vector<Pack> packs;
  std::vector<Path> photos;
  std::vector<W> genres;
  int skipped = 0, merged = 0;
  void scan(const Game& g, std::stop_token stop = {});
  void scanPhotos(const Game& g, std::stop_token stop = {});
};
bool isScreenshot(const Path& directory, const Path& file);
Path executableDir();
Path pickFolder(HWND window, const Path& current);
Path pickLauncher(HWND window);
void openPath(HWND window, const Path& p);
void checkLaunchSettings(const Ini& saved, const Ini& current);
void launch(HWND window, const Game& game, const Path& launcher);
}  // namespace chu

#endif  // UNI_TOOL_SRC_CORE_CORE_H_
