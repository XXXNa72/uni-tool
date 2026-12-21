// Offline MATE 2.50 experiment. The only inputs are the two read-only option
// tables and synthetic player selections. No game, account or plug-in is
// needed.
#include <array>
#define NOMINMAX
#include "runtime/contract.h"
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>

namespace {
using Table = std::array<int, 41>;  // tenths of an option unit

void check(bool ok, const char* why) {
  if (!ok) throw std::runtime_error(why);
}
template <class T>
T number(std::istream& stream) {
  T value{};
  stream.read(reinterpret_cast<char*>(&value), sizeof(value));
  return value;
}
std::string field(std::istream& stream) {
  const auto size = number<uint32_t>(stream);
  check(size > 0 && size <= 16, "unexpected field length");
  std::string text(size, ' ');
  stream.read(text.data(), size);
  return text;
}
Table readTable(const std::filesystem::path& path) {
  std::ifstream stream(path, std::ios::binary);
  stream.exceptions(std::ios::badbit | std::ios::failbit);
  Table table{};
  check(number<uint32_t>(stream) == table.size(), "expected 41 options");
  for (uint32_t i = 0; i < table.size(); ++i) {
    check(number<uint32_t>(stream) == i, "invalid option id");
    check(field(stream) == (i < 10 ? "ID_0" : "ID_") + std::to_string(i),
          "invalid option key");
    const auto label = field(stream);
    const auto value = number<double>(stream);
    number<std::array<char, 28>>(stream);  // flags and sort order
    const int tenths = int(i) - 20;
    size_t parsed{};
    const auto shown = std::stod(label, &parsed);
    check(parsed == label.size() && shown == value &&
              std::abs(value * 10 - tenths) < 1e-8,
          "label/value mismatch or unsupported option scale");
    table[i] = tenths;
  }
  check(stream.peek() == std::char_traits<char>::eof(),
        "unexpected table suffix");
  return table;
}

// Work on the value resolved for this play, never overwrite the selected ID.
std::optional<int> resolve(const Table& table, int id, int deltaTenths) {
  if (id < 0 || id >= int(table.size()) ||
      !chu::runtime::validDelta(deltaTenths))
    return std::nullopt;
  return chu::runtime::combinedTenths(table[id], deltaTenths);
}
}  // namespace

int wmain(int argc, wchar_t** argv) {
  try {
    const auto db = std::filesystem::path(argc > 1 ? argv[1] : L"D:/CHUNITHM") /
                    "data" / "db";
    const auto play =
        readTable(db / "PlayOptionPlayTimingOffsetTableRecord.bin");
    const auto judge =
        readTable(db / "PlayOptionJudgeTimingOffsetTableRecord.bin");
    unsigned total = 0, extended = 0;
    constexpr int limit = chu::runtime::maxDeltaTenths;
    for (const auto& table : {play, judge}) {
      check(!resolve(table, -1, 0) && !resolve(table, 41, 0),
            "unknown slot accepted");
      for (int id = 0; id < 41; ++id) {
        for (int delta = -limit; delta <= limit; ++delta) {
          const auto effective = resolve(table, id, delta);
          const auto expected = id - 20 + delta;
          check(effective == expected, "wrong effective value");
          ++total;
          if (std::abs(expected) > 20) ++extended;
          check(resolve(table, id, 0) == id - 20, "base value changed");
        }
      }
    }
    // Mock the two different pairs of fields in a player profile.
    struct Profile {
      int playTimingOffset, judgeTimingOffset, playTimingOffset_120,
          judgeTimingOffset_120;
    };
    const Profile player{23, 19, 18, 24};
    for (int pass = 0; pass < 2; ++pass) {
      check(resolve(play, player.playTimingOffset, -1) == 2 &&
                resolve(judge, player.judgeTimingOffset, 2) == 1,
            "60 mode");
      check(resolve(play, player.playTimingOffset_120, -1) == -3 &&
                resolve(judge, player.judgeTimingOffset_120, 2) == 6,
            "120 mode");
    }
    std::cout << "Read-only tables: A/B 41 slots each, ID_20 = 0, step 0.1\n"
              << "Simulated offsets: " << total << " valid, " << extended
              << " beyond the original range\n"
              << "Mock profiles: independent 60/120 fields, no accumulation. "
                 "No live integration.\n";
  } catch (const std::exception& e) {
    std::cerr << "Verification failed: " << e.what() << '\n';
    return 1;
  }
  return 0;
}
