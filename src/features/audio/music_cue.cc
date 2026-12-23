#include "features/audio/music_cue.h"
#include <QXmlStreamReader>
#include <QString>
#include <cmath>
#include <span>
#include <string_view>

namespace chu {
namespace {
W digits(int id, int width) {
  auto s = to_wstring(id);
  if (s.size() < size_t(width)) s.insert(0, size_t(width) - s.size(), L'0');
  return s;
}
bool packName(const W& s) {
  return s.size() == 4 && s[0] == L'A' &&
         s.find_first_not_of(L"ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789") ==
             W::npos;
}
W stem(int id) { return L"music" + digits(id, 4); }
int keyId(const W& key) {
  if (key.size() < 18 || key.size() > 20 || !packName(key.substr(0, 4)) ||
      key.compare(4, 6, L"_music") != 0 || !key.ends_with(L".acb"))
    return -1;
  auto number = key.substr(10, key.size() - 14);
  if (number.find_first_not_of(L"0123456789") != W::npos) return -1;
  int id = std::stoi(number);
  return digits(id, 4) == number ? id : -1;
}
void require(bool ok) {
  if (!ok) fail(L"音频包结构或播放指令不受支持，未写入任何文件。");
}
using BankView = std::span<const uint8_t>;
uint32_t get(BankView b, size_t pos, size_t n) {
  require(pos <= b.size() && n <= b.size() - pos && n <= 4);
  uint32_t v = 0;
  for (auto byte : b.subspan(pos, n)) v = (v << 8) | byte;
  return v;
}
void put(Bytes& b, size_t pos, uint32_t value) {
  for (int i = 3; i >= 0; --i) {
    b.at(pos + i) = uint8_t(value);
    value >>= 8;
  }
}
struct Range {
  size_t start, size;
};
// Read only the @UTF fields needed to follow a cue to its track. All offsets
// are relative to the containing table, including nested data and strings.
class Table {
  struct Col {
    size_t pos, width;
    int type;
    bool perRow;
  };
  // Tables live only while Layout parses the bank. Column names borrow the
  // table's bounded string pool; Layout keeps only offsets into the file.
  BankView b;
  size_t stride = 0, payload = 0, end = 0;
  std::string_view strings;
  std::map<std::string_view, Col> columns;
  std::string_view text(size_t off) const {
    require(off < strings.size());
    const auto last = strings.find('\0', off);
    require(last != std::string_view::npos);
    return strings.substr(off, last - off);
  }

 public:
  size_t rows = 0;
  Table(BankView file, Range region) : b(file) {
    const auto p = region.start;
    require(region.size >= 32 && p <= b.size() && region.size <= b.size() - p &&
            get(b, p, 4) == 0x40555446 && get(b, p + 4, 4) == region.size - 8);
    end = p + region.size;
    auto row = p + 8 + get(b, p + 10, 2);
    const auto stringStart = p + 8 + get(b, p + 12, 4);
    payload = p + 8 + get(b, p + 16, 4);
    stride = get(b, p + 26, 2);
    rows = get(b, p + 28, 4);
    auto count = get(b, p + 24, 2);
    require(row >= p + 32 && rows > 0 && rows <= 128 && count <= 128 &&
            row + rows * stride <= stringStart && stringStart <= payload &&
            payload <= end);
    const auto pool = b.subspan(stringStart, payload - stringStart);
    strings = {reinterpret_cast<const char*>(pool.data()), pool.size()};
    size_t schema = p + 32, offset = 0;
    constexpr size_t widths[] = {1, 1, 2, 2, 4, 4, 8, 8, 4, 8, 4, 8, 16};
    for (uint32_t i = 0; i < count; i++) {
      require(schema + 5 <= row);
      int f = b[schema], type = f & 15;
      require(type < int(std::size(widths)) &&
              ((f & 0xf0) == 0x50 || (f & 0xf0) == 0x30 || (f & 0xf0) == 0x10));
      auto name = text(get(b, schema + 1, 4));
      schema += 5;
      if (!(f & 0x60)) continue;
      bool perRow = (f & 0x40) != 0;
      size_t w = widths[type];
      require(columns
                  .emplace(name,
                           Col{perRow ? row + offset : schema, w, type, perRow})
                  .second);
      if (perRow)
        offset += w;
      else
        schema += w;
    }
    require(schema <= row && offset == stride);
  }
  size_t pos(std::string_view name, size_t row, int type) const {
    auto c = columns.find(name);
    require(row < rows && c != columns.end() && c->second.type == type);
    return c->second.pos + (c->second.perRow ? row * stride : 0);
  }
  uint32_t number(std::string_view name, size_t row = 0) const {
    auto c = columns.find(name);
    require(c != columns.end() && c->second.type <= 5);
    return get(b, pos(name, row, c->second.type), c->second.width);
  }
  std::string_view str(std::string_view name, size_t row = 0) const {
    return text(get(b, pos(name, row, 10), 4));
  }
  Range blob(std::string_view name, size_t row = 0) const {
    size_t p = pos(name, row, 11), start = payload + get(b, p, 4),
           len = get(b, p + 4, 4);
    require(start <= end && len <= end - start);
    return {start, len};
  }
  void exclusive(std::string_view name, Range r) const {
    require(rows == 1 && r.start <= end && r.size <= end - r.start);
    for (auto& [n, c] : columns)
      if (c.type == 11 && n != name) {
        auto v = blob(n);
        require(!v.size || v.start >= r.start + r.size ||
                v.start + v.size <= r.start);
      }
  }
};
// Supported MATE music banks have two independent event lists and one shared
// waveform. Only the music event gains a seven-byte pre-roll/seek. It fits
// in the aligned padding before the next root blob. No AWB data is touched.
struct Layout {
  size_t tablePos, tableSizePos, msPos, cmdPos, secondPos, body;
  int ms = 0, original = 0;
  Layout(const W& key, BankView b) {
    require(isMusicKey(key) && b.size() <= 1024 * 1024);
    Table root(b, {0, b.size()});
    require(root.rows == 1 && root.number("Version") == 0x01290000 &&
            root.str("Name") == utf8(stem(keyId(key))));
    Table cues(b, root.blob("CueTable")), names(b, root.blob("CueNameTable")),
        seq(b, root.blob("SequenceTable")), tracks(b, root.blob("TrackTable"));
    auto r = root.blob("TrackEventTable");
    Table events(b, r);
    require(cues.rows == 2 && names.rows == 2 && seq.rows == 2 &&
            tracks.rows == 2 && events.rows == 2 &&
            names.str("CueName", 0) == "music" &&
            names.str("CueName", 1) == "preview");
    for (unsigned i = 0; i < 2; i++) {
      auto indices = seq.blob("TrackIndex", i);
      require(
          names.number("CueIndex", i) == i && cues.number("CueId", i) == i &&
          cues.number("ReferenceType", i) == 3 &&
          cues.number("ReferenceIndex", i) == i &&
          seq.number("NumTracks", i) == 1 && indices.size == 2 &&
          get(b, indices.start, 2) == i && tracks.number("EventIndex", i) == i);
    }
    root.exclusive("CueTable", root.blob("CueTable"));
    root.exclusive("TrackEventTable", {r.start, 120});
    auto a = events.blob("Command", 0), p = events.blob("Command", 1);
    require((a.size == 10 || a.size == 17) &&
            r.size == (a.size == 10 ? 112 : 120) && a.start == r.start + 72 &&
            p.start == a.start + a.size && p.size == 27 &&
            get(b, p.start, 3) == 0x03e704 &&
            get(b, p.start + 7, 3) == 0x07d004 &&
            get(b, p.start + 14, 3) == 0x07d104);
    const auto padding = p.start + p.size;
    require(padding <= r.start + 120 &&
            std::ranges::all_of(b.subspan(padding, r.start + 120 - padding),
                                [](uint8_t v) { return v == 0; }));
    constexpr uint8_t note[] = {7, 0xd0, 4, 0, 2, 0, 0, 0, 0, 0};
    const auto music = b.subspan(a.start, a.size);
    require(std::ranges::equal(music.last(std::size(note)), note));
    if (a.size == 17) {
      const auto op = get(b, a.start, 3), v = get(b, a.start + 3, 4);
      require((op == 0x07d104 || op == 0x03e704) && v > 0 && v <= 60000);
      ms = op == 0x07d104 ? int(v) : -int(v);
    }
    tablePos = r.start;
    tableSizePos = root.pos("TrackEventTable", 0, 11) + 4;
    msPos = cues.pos("Length", 0, 4);
    cmdPos = events.pos("Command", 0, 11);
    secondPos = events.pos("Command", 1, 11);
    require(msPos != cues.pos("Length", 1, 4) && cmdPos != secondPos);
    body = a.start;
    auto duration = get(b, msPos, 4);
    require(duration > 0 && duration <= 3660000 && int(duration) > ms);
    original = int(duration) - ms;
  }
  Bytes edit(const Bytes& b, int target) const {
    if (target < -60000 || target > 60000 || original + target <= 0)
      fail(L"偏移超出范围，或裁剪后没有可播放的音乐。");
    Bytes result = b;
    if (ms == target) return result;
    size_t oldPrefix = ms ? 7 : 0, newPrefix = target ? 7 : 0;
    std::copy_n(b.begin() + body + oldPrefix, 37,
                result.begin() + body + newPrefix);
    std::fill(result.begin() + body + newPrefix + 37,
              result.begin() + tablePos + 120, 0);
    if (target) {
      result[body] = target > 0 ? 7 : 3;
      result[body + 1] = target > 0 ? 0xd1 : 0xe7;
      result[body + 2] = 4;
      put(result, body + 3, uint32_t(std::abs(target)));
    }
    const uint32_t length = target ? 120 : 112;
    put(result, tableSizePos, length);
    put(result, tablePos + 4, length - 8);
    put(result, cmdPos + 4, target ? 17 : 10);
    put(result, secondPos, target ? 17 : 10);
    put(result, msPos, uint32_t(original + target));
    return result;
  }
};
}  // namespace
bool isMusicKey(const W& name) { return keyId(name) >= 0; }
Path musicPath(const Game& game, const W& key) {
  int id = keyId(key);
  if (id < 0) fail(L"无效音频标识。");
  W pack = key.substr(0, 4);
  Path folder = pack == L"A000" ? game.base : game.options / pack;
  auto dir = folder / L"cueFile" / (L"cueFile" + digits(id, 6));
  auto p = dir / (stem(id) + L".acb");
  for (auto& item : {folder.parent_path(), folder, dir.parent_path(), dir, p})
    if (link(item)) fail(L"不支持重定向的音频路径。");
  return p;
}
MusicCue::MusicCue(W name, Bytes file)
    : key(std::move(name)), source(std::move(file)) {
  Layout layout(key, source);
  offsetMs = layout.ms;
  durationMs = layout.original;
}
Change MusicCue::change(int ms) const {
  auto out = Layout(key, source).edit(source, ms);
  Layout verify(key, out);
  require(verify.ms == ms && verify.original == durationMs &&
          verify.edit(out, offsetMs) == source);
  return {key, sha(source), std::move(out)};
}
void verifyMusicChange(const W& name, const Bytes& before, const Bytes& after) {
  Layout old(name, before), next(name, after);
  require(old.original == next.original && old.edit(before, next.ms) == after);
}
MusicCue findMusicCue(const Game& game, const Catalog& catalog,
                      const Song& song) {
  if (song.cueId < 0 || song.cueId > 999999)
    fail(L"该曲目没有有效的音频引用。");
  const auto name = stem(song.cueId);
  for (auto it = catalog.packs.rbegin(); it != catalog.packs.rend(); ++it) {
    if (!packName(it->name)) continue;
    auto key = it->name + L"_" + name + L".acb";
    auto p = musicPath(game, key), xml = p.parent_path() / L"CueFile.xml",
         bank = p.parent_path() / (name + L".awb");
    if (!fs::exists(xml) && !fs::exists(p)) continue;
    if (link(xml) || link(bank) || !fs::is_regular_file(bank))
      fail(L"音频索引或音轨不可用。");
    auto bytes = readText(xml, 65536);
    QXmlStreamReader doc(QByteArray::fromStdString(bytes));
    QStringList stack;
    QString acb, awb, id;
    while (!doc.atEnd()) {
      doc.readNext();
      if (doc.isStartElement())
        stack.append(doc.name().toString());
      else if (doc.isEndElement())
        stack.removeLast();
      else if (doc.isCharacters() && stack.size() == 3) {
        if (stack[1] == "acbFile" && stack[2] == "path") acb += doc.text();
        if (stack[1] == "awbFile" && stack[2] == "path") awb += doc.text();
        if (stack[1] == "name" && stack[2] == "id") id += doc.text();
      } else if (doc.isDTD())
        fail(L"音频索引不支持 DTD。");
    }
    require(!doc.hasError() && id == QString::number(song.cueId) &&
            acb.toStdWString() == p.filename().wstring() &&
            awb.toStdWString() == bank.filename().wstring());
    return MusicCue(key, read(p, 1024 * 1024));
  }
  fail(L"在基础包和扩展包中找不到该曲目的音频。");
}
}  // namespace chu
