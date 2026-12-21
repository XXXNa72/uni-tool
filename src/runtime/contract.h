#ifndef UNI_TOOL_SRC_RUNTIME_CONTRACT_H_
#define UNI_TOOL_SRC_RUNTIME_CONTRACT_H_

// Fixed-width, process-local session data for the x64 manager and x86 resource
// reader.
#include <windows.h>
#include <stdint.h>
#include <cstring>
#include <cstddef>

namespace chu::runtime {
#ifdef CHU_READER_TEST
inline constexpr wchar_t channel[] = L"Local\\CHUToolBox.UnitTest.Options";
#else
inline constexpr wchar_t channel[] = L"Local\\CHUToolBox.Mate250.Options.1";
#endif
inline constexpr uint32_t protocol = 0x43485402;
inline constexpr int bytes = 2318, slots = 41;
// The game's 41 labels are fixed. Only the local input has a range limit.
inline constexpr int maxDeltaTenths = 100;
constexpr bool validDelta(int n) {
  return n >= -maxDeltaTenths && n <= maxDeltaTenths;
}
constexpr int combinedTenths(int base, int delta) { return base + delta; }
enum Track : unsigned { Play, Judge, TrackCount };
struct Module {
  const char* id;
  const wchar_t* name;
  const wchar_t* table;
};
inline constexpr Module modules[TrackCount] = {
    {"playTimingOffset", L"A 判 · 目押",
     L"PlayOptionPlayTimingOffsetTableRecord.bin"},
    {"judgeTimingOffset", L"B 判 · 音押",
     L"PlayOptionJudgeTimingOffsetTableRecord.bin"}};

struct FileId {
  DWORD volume, high, low;
  bool matches(const BY_HANDLE_FILE_INFORMATION& f) const {
    return f.nFileSizeHigh == 0 && f.nFileSizeLow == bytes &&
           f.dwVolumeSerialNumber == volume && f.nFileIndexHigh == high &&
           f.nFileIndexLow == low && (high || low);
  }
};
struct Options {
  int32_t delta[TrackCount]{};  // tenths of an option unit
  bool valid() const {
    for (auto n : delta)
      if (!validDelta(n)) return false;
    return true;
  }
  bool active() const { return delta[Play] || delta[Judge]; }
};
struct Session {
  uint32_t version;
  wchar_t executable[MAX_PATH];
  Options options;
  FileId ids[TrackCount];
  volatile LONG connected;
  volatile LONG observed[TrackCount];  // one bit per numeric record, plus tail
                                       // coverage below
  volatile LONG tail[TrackCount];
  volatile LONG fault;
};
static_assert(sizeof(Session) == 580 && offsetof(Session, connected) == 556);
struct Table {
  unsigned char original[bytes]{}, adjusted[bytes]{};
  uint16_t positions[slots]{};
  bool decode(int delta) {
    if (!validDelta(delta)) return false;
    std::memcpy(adjusted, original, bytes);
    size_t p = 0;
    auto word = [&](int value) {
      if (p + 4 > bytes || std::memcmp(original + p, &value, 4)) return false;
      p += 4;
      return true;
    };
    if (!word(slots)) return false;
    for (int i = 0; i < slots; ++i) {
      const char id[] = {'I', 'D', '_', char('0' + i / 10), char('0' + i % 10)};
      if (!word(i) || !word(5) || p + 5 > bytes ||
          std::memcmp(original + p, id, 5))
        return false;
      p += 5;
      int n = i - 20, v = n < 0 ? -n : n;
      const char label[] = {'-', char('0' + v / 10), '.', char('0' + v % 10)};
      const int len = n == 0 ? 1 : n < 0 ? 4 : 3;
      if (!word(len) || p + len + 8 > bytes ||
          std::memcmp(original + p, label + (n >= 0), len))
        return false;
      p += len;
      const double raw = n / 10.;
      if (std::memcmp(original + p, &raw, 8)) return false;
      positions[i] = static_cast<uint16_t>(p);
      const double effective = combinedTenths(n, delta) / 10.;
      std::memcpy(adjusted + p, &effective, 8);
      p += 8;
      for (int j = 0; j < 5; ++j)
        if (!word(i == 20)) return false;
      if (!word(i * 10) || !word(1)) return false;
    }
    return p == bytes;
  }
  // Handle both whole-table and fragmented reads. Never accumulate a delta.
  bool apply(unsigned char* dest, unsigned pos, unsigned length) const {
    if (!dest || !length || pos >= bytes || length > bytes - pos) return false;
    if (std::memcmp(dest, original + pos, length))
      return std::memcmp(dest, adjusted + pos, length) == 0;
    std::memcpy(dest, adjusted + pos, length);
    return true;
  }
};
}  // namespace chu::runtime

#endif  // UNI_TOOL_SRC_RUNTIME_CONTRACT_H_
