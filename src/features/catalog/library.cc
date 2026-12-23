#include "core/core.h"
#include <xmllite.h>
#include <shlwapi.h>
#include <wrl/client.h>
#include <set>
#include <string_view>
namespace chu {
using Microsoft::WRL::ComPtr;
W chartConstant(int level, int hundredths) {
  if (level <= 0 || hundredths < 0 || hundredths > 99) return {};
  // Music.xml stores hundredths. Keep .0 and avoid rounding custom charts.
  W value = to_wstring(level) + L"." + to_wstring(hundredths / 10);
  if (hundredths % 10) value += to_wstring(hundredths % 10);
  return value;
}
namespace {
void checkScan(const std::stop_token& stop) {
  if (stop.stop_requested()) fail(L"已取消读取曲库。");
}
std::vector<Path> dirs(const Path& path, const std::stop_token& stop) {
  std::vector<Path> result;
  std::error_code ec;
  for (auto& it : fs::directory_iterator(
           path, fs::directory_options::skip_permission_denied, ec)) {
    checkScan(stop);
    if (it.is_directory(ec) && !link(it.path())) result.push_back(it.path());
  }
  std::ranges::sort(result);
  return result;
}
Song parse(const Path& dir, const W& pack) {
  Bytes bytes = read(dir / L"Music.xml", 1024 * 1024);
  ComPtr<IStream> stream;
  stream.Attach(SHCreateMemStream(bytes.data(), UINT(bytes.size())));
  ComPtr<IXmlReader> xml;
  if (!stream || FAILED(CreateXmlReader(
                     __uuidof(IXmlReader),
                     reinterpret_cast<void**>(xml.GetAddressOf()), nullptr)))
    fail(L"XML 组件不可用");
  xml->SetProperty(XmlReaderProperty_DtdProcessing, DtdProcessing_Prohibit);
  xml->SetProperty(XmlReaderProperty_MaxElementDepth, 64);
  if (FAILED(xml->SetInput(stream.Get()))) fail(L"无法读取谱面信息");
  Song song;
  song.folder = dir;
  song.pack = pack;
  int chart = -1, lv = 0, decimal = -1;
  Path chartFile;
  W designer;
  bool enabled = false;
  std::array<W, 65> names;
  XmlNodeType t{};
  HRESULT hr;
  while ((hr = xml->Read(&t)) == S_OK) {
    UINT d = 0;
    xml->GetDepth(&d);
    if (d >= names.size()) fail(L"XML 层级异常");
    const wchar_t* value = L"";
    UINT len = 0;
    if (t == XmlNodeType_Element) {
      xml->GetLocalName(&value, &len);
      names[d].assign(value, len);
      if (names[d] == L"MusicFumenData") {
        chartFile.clear();
        designer.clear();
        chart = -1;
        lv = 0;
        decimal = -1;
        enabled = false;
      }
    } else if (t == XmlNodeType_EndElement) {
      xml->GetLocalName(&value, &len);
      if (std::wstring_view(value, len) != L"MusicFumenData") continue;
      if (enabled && chart >= 0 && chart < 6) {
        song.levels[chart] =
            chart == 5 ? L"WE" : to_wstring(lv) + (decimal >= 50 ? L"+" : L"");
        if (chart != 5) song.constants[chart] = chartConstant(lv, decimal);
        song.charts[chart] = chartFile;
        song.designers[chart] = designer;
      }
    } else if ((t == XmlNodeType_Text || t == XmlNodeType_CDATA) && d >= 2) {
      xml->GetValue(&value, &len);
      W s(value, len);
      const auto& k = names[d - 1];
      const auto& parent = names[d - 2];
      if (parent == L"name" && d == 3) {
        if (k == L"str") song.title = s;
        if (k == L"id") song.id = std::stoi(s);
      } else if (d == 3 && parent == L"cueFileName" && k == L"id") {
        if (!s.empty() && s.size() <= 6 &&
            s.find_first_not_of(L"0123456789") == W::npos)
          song.cueId = std::stoi(s);
      } else if (parent == L"artistName" && k == L"str")
        song.artist = s;
      else if (names[1] == L"genreNames" && k == L"str" && song.genre.empty())
        song.genre = s;
      else if (parent == L"jaketFile" && k == L"path" &&
               Path(s).filename() == s && lower(Path(s).extension()) == L".dds")
        song.jacket = dir / s;
      else if (names[1] == L"fumens") {
        if (parent == L"type" && k == L"id") chart = std::stoi(s);
        if (parent == L"file" && k == L"path" && Path(s).filename() == s &&
            s.find(L':') == W::npos && lower(Path(s).extension()) == L".c2s")
          chartFile = dir / s;
        if (k == L"notesDesigner" ||
            (parent == L"notesDesigner" && k == L"str"))
          designer = s;
        if (k == L"enable") enabled = s == L"true";
        if (k == L"level") lv = std::stoi(s);
        if (k == L"levelDecimal") decimal = std::stoi(s);
      }
    }
  }
  if (FAILED(hr) || song.id < 0 || song.title.empty()) fail(L"谱面信息缺失");
  if (song.genre.empty()) song.genre = L"其他";
  song.keywords = lower(song.title + L" " + song.artist + L" " + song.genre +
                        L" " + pack + L" " + to_wstring(song.id));
  return song;
}
}  // namespace
void Catalog::scan(const Game& g, std::stop_token stop) {
  checkScan(stop);
  *this = Catalog{};
  std::vector<Path> folders = {g.base};
  for (auto& path : dirs(g.options, stop)) {
    auto s = lower(path.filename());
    if (s.size() == 4 && s.front() == L'a') folders.push_back(path);
  }
  std::map<int, Song> music;
  for (auto& path : folders) {
    checkScan(stop);
    if (!fs::is_directory(path)) continue;
    Pack pack{path.filename(), path, 0, int(dirs(path, stop).size())};
    for (auto& folder : dirs(path / L"music", stop)) {
      checkScan(stop);
      if (!fs::exists(folder / L"Music.xml")) continue;
      try {
        Song song = parse(folder, pack.name);
        auto prev = music.find(song.id);
        if (prev != music.end()) {
          ++merged;
          for (size_t i = 0; i < song.charts.size(); ++i) {
            const auto& fallback = prev->second.charts[i];
            if (!song.levels[i].empty() && !song.charts[i].empty() &&
                !fs::exists(song.charts[i]) &&
                song.charts[i].filename() == fallback.filename() &&
                fs::is_regular_file(fallback))
              song.charts[i] = fallback;
          }
          if (song.jacket.empty() || !fs::exists(song.jacket))
            song.jacket = prev->second.jacket;
        }
        music[song.id] = std::move(song);
        ++pack.songs;
      } catch (const std::exception&) {
        ++skipped;
      }
    }
    packs.push_back(std::move(pack));
  }
  std::set<W> kinds;
  songs.reserve(music.size());
  for (auto& item : music) {
    kinds.insert(item.second.genre);
    songs.push_back(std::move(item.second));
  }
  genres.assign(kinds.begin(), kinds.end());
  scanPhotos(g, stop);
}

bool isScreenshot(const Path& directory, const Path& file) {
  if (file.parent_path() != directory) return false;
  const auto ext = lower(file.extension());
  std::error_code ec;
  return (ext == L".png" || ext == L".jpg" || ext == L".jpeg") &&
         fs::is_regular_file(file, ec) && !link(file);
}

void Catalog::scanPhotos(const Game& g, std::stop_token stop) {
  checkScan(stop);
  photos.clear();
  std::error_code ec;
  for (fs::directory_iterator it(g.screens, ec), end; !ec && it != end;
       it.increment(ec)) {
    checkScan(stop);
    if (isScreenshot(g.screens, it->path())) photos.push_back(it->path());
  }
  std::ranges::sort(photos, std::ranges::greater{});
}
}  // namespace chu
