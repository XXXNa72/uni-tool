#ifndef UNI_TOOL_SRC_FEATURES_CHARTS_CHART_H_
#define UNI_TOOL_SRC_FEATURES_CHARTS_CHART_H_

#include "core/core.h"
#include <string_view>

class QWidget;
namespace chu {
enum class Kind {
  Tap,
  Critical,
  Hold,
  Slide,
  Flick,
  Air,
  AirHold,
  Mine,
  AirLine
};
struct ChartNote {
  Kind kind = Kind::Tap;
  int start = 0, end = 0;
  double left = 0, width = 1, toLeft = 0, toWidth = 1;
  double ms = 0, endMs = 0;
  bool head = true, tail = true, ex = false;
  int direction = 0;
};
struct Tempo {
  int tick = 0;
  double bpm = 120, ms = 0;
};
struct Meter {
  int tick = 0, unit = 4, beats = 4;
};
// One playable time, shared by simultaneous heads and long-note ends.
struct Onset {
  int tick;
  double ms;
  // Reduced fraction of the current measure, starting at 0/1.
  int numerator = 0, denominator = 1;
};
using TimingLimits = std::array<double, 3>;
inline constexpr TimingLimits defaultLimits{100. / 3, 200. / 3, 100.};

// A visible part of a key's window, in lane units and absolute chart
// milliseconds. Several adjacent rectangles may belong to one partially
// overlapped critical.
struct JudgmentBand {
  size_t noteIndex;
  int grade;  // 0 = JUSTICE CRITICAL, 1 = JUSTICE, 2 = ATTACK
  double left, right, beginMs, endMs;
};
struct Chart {
  int resolution = 384, judgments = 0, skipped = 0;
  int firstTick = 0, lastTick = 0;
  int fileFirstMs = -1, fileLastMs = -1;
  double firstMs = 0, lastMs = 0;
  W creator;
  bool scrollEffects = false;
  std::vector<Tempo> tempos;
  std::vector<Meter> meters;
  std::vector<ChartNote> notes;
  std::vector<Onset> onsets;
  std::array<int, 160> density{};
  double timeAt(double tick) const;
  double tickAt(double ms) const;
  double bpmAt(double ms) const;
  std::vector<JudgmentBand> judgmentBands(
      const TimingLimits& limits = defaultLimits) const;
  static Chart parse(std::string_view text);
  static Chart load(const Path& path);
};
void previewChart(QWidget* parent, const Song& song, int difficulty,
                  const Path& local);
}  // namespace chu

#endif  // UNI_TOOL_SRC_FEATURES_CHARTS_CHART_H_
