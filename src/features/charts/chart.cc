#include "features/charts/chart.h"
#include <charconv>
#include <cmath>
#include <tuple>
#include <limits>
#include <iterator>
#include <numeric>
#include <span>

namespace chu {
namespace {
using Text = std::string_view;
struct Row {
  std::array<Text, 16> parts{};
  int count = 0;
  explicit Row(Text text) {
    while (count < int(parts.size())) {
      auto start = text.find_first_not_of(" \t\r");
      if (start == Text::npos) break;
      text.remove_prefix(start);
      auto end = text.find_first_of(" \t\r");
      parts[count++] = text.substr(0, end);
      if (end == Text::npos) break;
      text.remove_prefix(end);
    }
  }
  Text operator[](int i) const { return parts[i]; }
  template <class T = int>
  T number(int i, T fallback = T(-1)) const {
    auto s = parts[i];
    if (s.empty()) return fallback;
    T n{};
    auto result = std::from_chars(s.data(), s.data() + s.size(), n);
    if (result.ec != std::errc() || result.ptr != s.data() + s.size() ||
        !std::isfinite(double(n)))
      return fallback;
    return n;
  }
};
const Tempo& tempoAt(std::span<const Tempo> all, double value, auto key) {
  const auto i = std::ranges::upper_bound(all, value, {}, key);
  return i == all.begin() ? all.front() : *std::prev(i);
}
bool lane(double l, double w) {
  return l >= -256 && l <= 256 && w > 0 && w <= 256;
}
constexpr int maxTick = 10000000;
}  // namespace
double Chart::timeAt(double tick) const {
  const auto& t = tempoAt(tempos, tick, &Tempo::tick);
  return t.ms + (tick - t.tick) * 240000. / (resolution * t.bpm);
}
double Chart::tickAt(double ms) const {
  const auto& t = tempoAt(tempos, ms, &Tempo::ms);
  return t.tick + (ms - t.ms) * resolution * t.bpm / 240000.;
}
double Chart::bpmAt(double ms) const {
  return tempoAt(tempos, ms, &Tempo::ms).bpm;
}
Chart Chart::load(const Path& path) {
  if (path.empty() || lower(path.extension()) != L".c2s" ||
      !fs::is_regular_file(path) || link(path))
    fail(L"未找到可读取的 .c2s 谱面文件。");
  return parse(readText(path, 8 * 1024 * 1024));
}
Chart Chart::parse(std::string_view text) {
  if (text.empty() || text.find('\0') != Text::npos)
    fail(L"谱面为空或不是文本格式。");
  if (text.substr(0, 3) == "\xef\xbb\xbf") text.remove_prefix(3);
  Chart out;
  std::map<int, double> bpms;
  std::map<int, Meter> meters;
  int first = -1, final = -1;
  auto duration = [](double tempo) {
    return tempo >= 0.01 && tempo <= 1000000;
  };
  while (!text.empty()) {
    auto p = text.find('\n');
    auto line = text.substr(0, p);
    text.remove_prefix(p == Text::npos ? text.size() : p + 1);
    if (line.size() > 8192) {
      ++out.skipped;
      continue;
    }
    Row r(line);
    auto k = r[0];
    if (!r.count || k[0] == '#' || k[0] == '/') continue;
    if (k == "RESOLUTION") {
      int res = r.number(1);
      if (res < 4 || res > 65536) fail(L"谱面时间分辨率无效。");
      out.resolution = res;
      continue;
    }
    if (k == "CREATOR") {
      if (r.count > 1)
        out.creator =
            wide(trim(S(line.substr(size_t(r[1].data() - line.data())))));
      continue;
    }
    if (k == "BPM_DEF") {
      double bpm = r.number<double>(1);
      if (duration(bpm)) bpms.emplace(0, bpm);
      continue;
    }
    if (k == "T_FIRST_RES") {
      first = r.number(1);
      continue;
    }
    if (k == "T_FINAL_RES") {
      final = r.number(1);
      continue;
    }
    if (k == "T_FIRST_MSEC") {
      out.fileFirstMs = r.number(1);
      continue;
    }
    if (k == "T_FINAL_MSEC") {
      out.fileLastMs = r.number(1);
      continue;
    }
    if (k == "T_JUDGE_ALL") {
      out.judgments = std::max(0, r.number(1));
      continue;
    }
    if (k == "SFL" || k == "SLP" || k == "SLA" || k == "STP" || k == "DCM") {
      out.scrollEffects = true;
      continue;
    }
    if (k.substr(0, 2) == "T_" || k == "VERSION" || k == "MUSIC" ||
        k == "SEQUENCEID" || k == "DIFFICULT" || k == "LEVEL" ||
        k == "MET_DEF" || k == "CLK_DEF" || k == "CLK" || k == "TUTORIAL" ||
        k.substr(0, 10) == "PROGJUDGE_")
      continue;
    auto measure = r.number(1), offset = r.number(2);
    const auto position = int64_t(measure) * out.resolution + offset;
    if (measure < 0 || offset < 0 || position > maxTick) {
      ++out.skipped;
      continue;
    }
    int tick = int(position);
    if (k == "BPM") {
      double bpm = r.number<double>(3);
      if (!duration(bpm)) fail(L"谱面 BPM 无效。");
      bpms[tick] = bpm;
      continue;
    }
    if (k == "MET") {
      int unit = r.number(3), beats = r.number(4);
      if (unit > 0 && unit <= 256 && beats > 0 && beats <= 4096)
        meters[tick] = {tick, unit, beats};
      continue;
    }
    ChartNote n;
    n.start = tick;
    n.left = n.toLeft = r.number<double>(3, -999);
    n.width = n.toWidth = r.number<double>(4);
    int len = 0;
    if (k == "TAP")
      n.kind = Kind::Tap;
    else if (k == "CHR")
      n.kind = Kind::Critical;
    else if (k == "MNE")
      n.kind = Kind::Mine;
    else if (k == "FLK")
      n.kind = Kind::Flick;
    else if (k == "HLD" || k == "HXD") {
      n.kind = Kind::Hold;
      len = r.number(5);
      n.ex = k == "HXD";
    } else if (k == "SLD" || k == "SLC" || k == "SXD" || k == "SXC") {
      n.kind = Kind::Slide;
      n.tail = k[2] == 'D';
      n.ex = k[1] == 'X';
      len = r.number(5);
      n.toLeft = r.number<double>(6, -999);
      n.toWidth = r.number<double>(7, n.width);
    } else if (k == "AHD" || k == "AHX") {
      n.kind = Kind::AirHold;
      n.head = r[5] != "AHD";
      len = r.number(6);
    } else if (k == "ASC" || k == "ASD" || k == "ALD") {
      n.kind = k == "ALD" ? Kind::AirLine : Kind::AirHold;
      n.head = r[5] != "ASC" && r[5] != "ASD";
      n.tail = k != "ASC";
      len = r.number(7);
      n.toLeft = r.number<double>(8, -999);
      n.toWidth = r.number<double>(9);
    } else if (k == "AIR" || k == "AUL" || k == "AUR" || k == "ADL" ||
               k == "ADR" || k == "ADW") {
      n.kind = Kind::Air;
      n.direction = (k == "AUL" || k == "ADL")   ? -1
                    : (k == "AUR" || k == "ADR") ? 1
                                                 : 0;
      n.ex = k[1] == 'D';
    } else {
      ++out.skipped;
      continue;
    }
    if (len < 0 || len > maxTick - tick || !lane(n.left, n.width) ||
        !lane(n.toLeft, n.toWidth)) {
      ++out.skipped;
      continue;
    }
    n.end = tick + len;
    if (out.notes.size() >= 100000) fail(L"谱面过大，无法预览。");
    out.notes.push_back(n);
  }
  if (out.notes.empty()) fail(L"没有可预览的音符。请检查当前难度的谱面。");
  if (bpms.empty() || bpms.begin()->first != 0) fail(L"谱面缺少初始 BPM。");
  double ms = 0;
  for (auto [tick, bpm] : bpms) {
    if (!out.tempos.empty()) {
      const auto& prev = out.tempos.back();
      ms += (tick - prev.tick) * 240000. / (out.resolution * prev.bpm);
    }
    out.tempos.push_back({tick, bpm, ms});
  }
  meters.emplace(0, Meter{});
  for (auto& entry : meters) out.meters.push_back(entry.second);
  std::ranges::stable_sort(out.notes, {}, &ChartNote::start);
  // SLC/SXC describe intermediate slide segments. Only draw a new head when a
  // path begins.
  std::map<std::tuple<int, double, double>, int> joins;
  int maxEnd = 0;
  for (auto& n : out.notes) {
    n.ms = out.timeAt(n.start);
    n.endMs = out.timeAt(n.end);
    if (n.kind == Kind::Slide) {
      auto it = joins.find({n.start, n.left, n.width});
      if (it != joins.end() && it->second > 0) {
        n.head = false;
        --it->second;
      }
      if (!n.tail) ++joins[{n.end, n.toLeft, n.toWidth}];
    }
    maxEnd = std::max(maxEnd, n.end);
    if (n.kind == Kind::AirLine) continue;
    if (n.head) out.onsets.push_back({n.start, n.ms});
    if (n.tail && n.end > n.start) out.onsets.push_back({n.end, n.endMs});
  }
  out.firstTick =
      first >= 0 && first <= maxEnd ? first : out.notes.front().start;
  out.lastTick = final >= out.firstTick && final <= maxTick ? final : maxEnd;
  out.firstMs = out.timeAt(out.firstTick);
  out.lastMs = out.timeAt(out.lastTick);
  if (!std::isfinite(out.lastMs) || out.lastMs > 7200000 ||
      out.lastMs < out.firstMs)
    fail(L"谱面时长异常。");
  std::ranges::sort(out.onsets, {}, &Onset::tick);
  for (const auto& onset : out.onsets) {
    auto bin = int(std::clamp(onset.ms / (out.lastMs + 1000), 0., .9999) *
                   out.density.size());
    ++out.density[bin];
  }
  const auto duplicates = std::ranges::unique(out.onsets, {}, &Onset::tick);
  out.onsets.erase(duplicates.begin(), duplicates.end());
  auto meter = out.meters.begin();
  for (auto& onset : out.onsets) {
    while (std::next(meter) != out.meters.end() &&
           std::next(meter)->tick <= onset.tick)
      ++meter;
    // Scale both lengths by the beat unit so even fractional ticks per
    // measure stay exact. Each meter change starts a new measure.
    const auto bar = int64_t(out.resolution) * meter->beats;
    const auto offset = int64_t(onset.tick - meter->tick) * meter->unit % bar;
    const auto divisor = std::gcd(offset, bar);
    onset.numerator = int(offset / divisor);
    onset.denominator = int(bar / divisor);
  }
  return out;
}

// For each horizontal interval, keep the closest earlier (then later) head.
// The two sweeps use the whole chart so zooming or cutting a column never
// changes a judgment. See sections 2-2 and 2-3 of the analysis in README.
std::vector<JudgmentBand> Chart::judgmentBands(
    const TimingLimits& limits) const {
  std::vector<size_t> heads;
  for (size_t i = 0; i < notes.size(); ++i) {
    const auto& n = notes[i];
    if (!n.head || n.left >= 16 || n.left + n.width <= 0) continue;
    if (n.kind == Kind::Tap || n.kind == Kind::Critical ||
        n.kind == Kind::Hold || n.kind == Kind::Slide)
      heads.push_back(i);
  }
  std::vector<JudgmentBand> bands;
  bands.reserve(heads.size() * 6);
  constexpr double epsilon =
      1e-7;  // suppress floating point remnants at exact 4F/8F boundaries
  for (int side : {-1, 1}) {
    if (side > 0) std::reverse(heads.begin(), heads.end());
    const double none = std::numeric_limits<double>::infinity();
    // [x, next x) -> most recent head time. Retain fractional lane boundaries.
    std::map<double, double> adjacent{{0., none}, {16., none}};
    auto split = [&](double x) {
      auto next = adjacent.upper_bound(x);
      auto current = std::prev(next);
      if (current->first == x) return current;
      return adjacent.emplace_hint(next, x, current->second);
    };
    for (size_t first = 0; first < heads.size();) {
      size_t last = first + 1;
      while (last < heads.size() &&
             notes[heads[last]].start == notes[heads[first]].start)
        ++last;
      for (size_t k = first; k < last; ++k) {
        const auto index = heads[k];
        const auto& n = notes[index];
        const double left = std::max(0., n.left),
                     right = std::min(16., n.left + n.width);
        if (left >= right) continue;
        const bool ex = n.kind == Kind::Critical || n.ex;
        const double criticalLimit = ex ? limits[2] : limits[0];
        auto add = [&](int grade, double x, double to, double inner,
                       double outer) {
          if (outer - inner <= epsilon) return;
          const double a = n.ms + side * inner, b = n.ms + side * outer;
          JudgmentBand band{index, grade,          x,
                            to,    std::min(a, b), std::max(a, b)};
          // Coalesce adjacent pieces to avoid artificial seams inside a key.
          if (grade == 0 && !bands.empty()) {
            auto& prev = bands.back();
            if (prev.noteIndex == index && prev.grade == 0 && prev.right == x &&
                prev.beginMs == band.beginMs && prev.endMs == band.endMs) {
              prev.right = to;
              return;
            }
          }
          bands.push_back(band);
        };
        double whole = limits[2];
        auto stop = split(right);
        for (auto it = split(left); it != stop; ++it) {
          const double midpoint = std::abs(n.ms - it->second) * .5;
          whole = std::min(whole, midpoint);
          // JC (including the entire EX window) loses only the common lanes.
          add(0, it->first, std::next(it)->first, 0.,
              std::min(criticalLimit, midpoint));
        }
        // Any positive horizontal overlap cuts J and ATTACK across the whole
        // key.
        if (!ex) {
          add(1, left, right, limits[0], std::min(limits[1], whole));
          add(2, left, right, limits[1], whole);
        }
      }
      // All simultaneous notes query the same state and do not clip one
      // another.
      for (size_t k = first; k < last; ++k) {
        const auto& n = notes[heads[k]];
        const double left = std::max(0., n.left),
                     right = std::min(16., n.left + n.width);
        if (left >= right) continue;
        auto start = split(left);
        auto stop = split(right);
        start->second = n.ms;
        adjacent.erase(std::next(start), stop);
      }
      first = last;
    }
  }
  std::ranges::sort(bands, {}, &JudgmentBand::noteIndex);
  return bands;
}
}  // namespace chu
