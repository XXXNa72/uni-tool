#include "support.h"
#include "features/charts/chart.h"
#include <QDir>
#include <QTemporaryDir>
#include <QWidget>
#include <cmath>
#include <initializer_list>
#include <iostream>

namespace chu::tests {
// Chapter 2 (overlap) and 4 (BPM 220 vs 225) examples, with times in ms.
static void judgmentTests() {
  auto intervals = [](const std::string& rows,
                      TimingLimits limits = defaultLimits) {
    return Chart::parse("RESOLUTION 1000\nBPM 0 0 240\n" + rows)
        .judgmentBands(limits);
  };
  auto at = [](const auto& bands, size_t index, double lane, double ms) {
    int grade = -1;
    for (const auto& b : bands) {
      if (b.noteIndex != index || lane < b.left || lane >= b.right ||
          ms < b.beginMs || ms > b.endMs)
        continue;
      if (grade < 0 || grade > b.grade) grade = b.grade;
    }
    return grade;
  };
  auto pair = intervals("TAP 0 100 0 6\nTAP 0 200 5 6\n");
  check(at(pair, 0, 1, 149) == 1 && at(pair, 0, 1, 151) == -1 &&
            at(pair, 0, 1, 173) == -1,
        "late J and A clipped across first key");
  check(at(pair, 1, 9, 149) == -1 && at(pair, 1, 9, 151) == 1 &&
            at(pair, 1, 9, 128) == -1,
        "early J and A clipped across second key");
  check(at(pair, 0, 5.5, 10) == 2 && at(pair, 1, 5.5, 290) == 2,
        "outside-facing windows preserved");
  auto partial = intervals("TAP 0 100 0 6\nTAP 0 140 4 6\n");
  check(at(partial, 0, 3, 130) == 0 && at(partial, 0, 5, 130) == -1 &&
            at(partial, 0, 3, 137) == -1,
        "partial JC, full J cutoff");
  check(at(partial, 1, 5, 110) == -1 && at(partial, 1, 8, 110) == 0,
        "partial JC on earlier side");
  auto ex = intervals("CHR 0 100 0 8\nTAP 0 180 2 2\nTAP 0 220 5 4\n");
  check(at(ex, 0, 1, 195) == 0 && at(ex, 0, 3, 141) == -1 &&
            at(ex, 0, 6, 159) == 0 && at(ex, 0, 6, 161) == -1,
        "per-lane EX clipping");
  check(at(ex, 1, 3, 139) == -1 && at(ex, 1, 3, 142) == 1,
        "ordinary key after EX");
  auto same = intervals("TAP 0 100 0 4\nTAP 0 100 1 3\nTAP 0 140 4 4\n");
  check(at(same, 0, 2, 198) == 2 && at(same, 1, 2, 10) == 2 &&
            at(same, 2, 5, 45) == 2,
        "touching edges and simultaneous keys do not cut");
  auto chain =
      intervals("TAP 0 100 0 3\nTAP 0 120 8 4\nTAP 0 200 2 4\nTAP 0 260 4 4\n");
  check(at(chain, 2, 3, 149) == -1 && at(chain, 2, 3, 152) == 1 &&
            at(chain, 2, 5, 231) == -1 && at(chain, 2, 3, 231) == 0,
        "independent neighbors with unrelated note in between");
  auto longNotes = intervals(
      "HLD 0 100 0 4 200\nSLC 0 200 0 4 40 4 4\nSLD 0 240 4 4 40 8 4\n"
      "TAP 0 320 0 4\nFLK 0 330 0 4\nAIR 0 340 0 4\n");
  check(at(longNotes, 0, 1, 155) == -1 && at(longNotes, 1, 1, 145) == -1 &&
            at(longNotes, 2, 6, 240) == -1,
        "only long-note heads participate");
  check(at(longNotes, 3, 2, 265) == 1 && at(longNotes, 3, 2, 415) == 2,
        "tails, AIR and FLICK do not shorten a TAP");
  auto airOnly = intervals(
      "AIR 0 100 0 4\nAHD 0 145 0 4 HLD 90 DEF\nAUL 0 180 1 3\nADW 0 200 1 "
      "4\n");
  check(airOnly.empty(),
        "AIR and AIR HOLD retain their graphics without judgment overlays");
  auto underAir =
      intervals("TAP 0 100 0 6\nAIR 0 105 0 6\nAHD 0 125 0 4 HLD 90 DEF\n");
  check(underAir.size() == 6 && at(underAir, 0, 2, 199) == 2,
        "AIR heads never clip a ground window");
  auto changed = intervals("TAP 0 100 0 4\nTAP 0 140 0 4\nBPM 0 120 120\n");
  check(at(changed, 0, 2, 129) == 0 && at(changed, 0, 2, 131) == -1 &&
            at(changed, 1, 2, 131) == 0,
        "midpoint in time across BPM change");
  auto custom = intervals("TAP 0 100 0 4\nTAP 0 180 1 2\n", {10., 20., 45.});
  check(at(custom, 0, 2, 135) == 2 && at(custom, 0, 2, 141) == -1 &&
            at(custom, 0, 2, 54) == -1,
        "custom limits still clip at midpoint");
  for (int bpm : {220, 225})
    for (int divisor : {8, 16}) {
      auto chart = Chart::parse("RESOLUTION 384\nBPM 0 0 " +
                                std::to_string(bpm) + "\nTAP 0 0 4 4\nTAP 0 " +
                                std::to_string(384 / divisor) + " 4 4\n");
      bool remains = false;
      for (auto& b : chart.judgmentBands()) {
        if (b.noteIndex == 0 && b.beginMs >= 0 &&
            b.grade == (divisor == 8 ? 2 : 1))
          remains = true;
      }
      check(remains == (bpm == 220),
            "BPM 225 threshold and thin remnant at 220");
    }
}

static void divisionTests() {
  struct Position {
    int tick, numerator, denominator;
  };
  auto expect = [](const Chart& chart, std::initializer_list<Position> expected) {
    check(chart.onsets.size() == expected.size(), "one marker per onset tick");
    size_t i = 0;
    for (auto [tick, numerator, denominator] : expected) {
      const auto& onset = chart.onsets[i++];
      check(onset.tick == tick && onset.numerator == numerator &&
                onset.denominator == denominator,
            "onset gives a reduced fraction of its current measure");
      check(std::abs(onset.ms - chart.timeAt(tick)) < .001,
            "measure position aligns with the rendered onset");
    }
  };
  auto tempo = Chart::parse(
      "RESOLUTION 384\nBPM 0 0 120\nBPM 0 96 240\n"
      "TAP 0 0 0 4\nTAP 0 12 0 4\nTAP 0 16 0 4\nTAP 0 24 0 4\n"
      "TAP 0 32 0 4\nTAP 0 48 0 4\nTAP 0 64 0 4\nTAP 0 72 0 4\n"
      "TAP 0 96 0 4\nTAP 0 120 0 4\n");
  // The run across the tempo change reads 3/16, 1/4, 5/16.
  expect(tempo, {{0, 0, 1}, {12, 1, 32}, {16, 1, 24}, {24, 1, 16},
                 {32, 1, 12}, {48, 1, 8}, {64, 1, 6}, {72, 3, 16},
                 {96, 1, 4}, {120, 5, 16}});
  check(std::abs(tempo.onsets.back().ms - 562.5) < .001,
        "tempo changes elapsed time without changing the grid");
  expect(Chart::parse("BPM 0 0 120\nTAP 0 80 0 4\nTAP 0 96 0 4\n"
                      "TAP 0 112 0 4\nTAP 1 84 0 4\nTAP 1 96 0 4\n"
                      "TAP 1 108 0 4\n"),
         {{80, 5, 24}, {96, 1, 4}, {112, 7, 24},
          {468, 7, 32}, {480, 1, 4}, {492, 9, 32}});
  expect(Chart::parse("BPM 0 0 120\nTAP 0 288 0 4\nTAP 1 0 0 4\n"
                      "TAP 1 24 0 4\nTAP 1 96 0 4\nTAP 1 288 0 4\n"),
         {{288, 3, 4}, {384, 0, 1}, {408, 1, 16}, {480, 1, 4}, {672, 3, 4}});

  // The chord has one marker. The joined slide and decorative AIR line add
  // no intermediate markers. The hold ends on the new 6/8 grid.
  expect(Chart::parse(
             "BPM 0 0 120\nMET 0 108 8 6\n"
             "HLD 0 0 0 4 132\nTAP 0 0 4 4\nAIR 0 0 4 4 TAP DEF\n"
             "SLC 0 24 8 4 24 10 4\nSLD 0 48 10 4 24 12 4\n"
             "ALD 0 84 0 4 TAP 0 8 4 4\nTAP 0 108 0 4\nTAP 0 156 0 4\n"
             "TAP 1 12 0 4\nTAP 1 60 0 4\n"),
         {{0, 0, 1}, {24, 1, 16}, {72, 3, 16}, {108, 0, 1},
          {132, 1, 12}, {156, 1, 6}, {396, 0, 1}, {444, 1, 6}});
  expect(Chart::parse("RESOLUTION 1000\nBPM 0 0 120\nTAP 1 50 0 4\n"),
         {{1050, 1, 20}});
  // A 3/16 measure at this resolution lasts exactly 187.5 ticks.
  expect(Chart::parse("RESOLUTION 1000\nBPM 0 0 120\nMET 0 0 16 3\n"
                      "TAP 0 187 0 4\nTAP 0 188 0 4\nTAP 0 375 0 4\n"),
         {{187, 374, 375}, {188, 1, 375}, {375, 0, 1}});
}

void chartTests() {
  check(chartConstant(10, 0) == L"10.0" && chartConstant(14, 10) == L"14.1" &&
            chartConstant(14, 50) == L"14.5" &&
            chartConstant(14, 90) == L"14.9",
        "decimal chart levels from hundredths");
  check(chartConstant(13, 5) == L"13.05" && chartConstant(13, 75) == L"13.75",
        "preserve nonstandard hundredths");
  check(chartConstant(0, 0).empty() && chartConstant(12, -1).empty() &&
            chartConstant(12, 100).empty(),
        "unknown chart constants must not be fabricated");
  Song levelSample;
  levelSample.levels[5] = L"WE";
  levelSample.levels[3] = L"13+";
  check(levelSample.levelText(5, true) == L"WE" &&
            levelSample.levelText(3, true) == L"13+" &&
            levelSample.levelText(4, true).empty(),
        "preserve WE, unknown and absent charts");
  judgmentTests();
  divisionTests();
  fs::create_directories(fs::current_path() / L"build" / L"views");
  QWidget host;
  host.setAttribute(Qt::WA_DontShowOnScreen);
  QTemporaryDir scratch(QDir::currentPath() + "/build/synthetic-XXXXXX");
  if (!scratch.isValid())
    throw std::runtime_error("preview test temporary directory");
  const auto work = std::filesystem::path(scratch.path().toStdWString());
  std::string content =
      "RESOLUTION\t384\nMET\t0\t0\t4\t4\nBPM\t0\t0\t120\nBPM\t0\t192\t240\n"
      "TAP\t0\t96\t1\t4\nHLD\t1\t0\t6\t3\t96\n";
  for (int i = 2; i <= 33; ++i) {
    content += "TAP\t" + std::to_string(i) + "\t96\t" + std::to_string(i % 12) +
               "\t4\n";
    content += "TAP\t" + std::to_string(i) + "\t192\t8\t8\n";
  }
  content +=
      "AIR 2 96 2 4 TAP DEF\nAHD 2 192 8 8 TAP 288 DEF\nADW 3 192 8 8 TAP "
      "DEF\nTAP 4 72 0 4\nTAP 4 120 8 4\n";
  auto score = chu::Chart::parse(content);
  check(score.bpmAt(999.) == 120 && score.bpmAt(1000.) == 240 &&
            score.tickAt(1000.) == 192 && score.timeAt(192) == 1000.,
        "the new BPM applies exactly at the tempo change");
  check(score.notes[2].kind == Kind::Tap && score.notes[3].kind == Kind::Air &&
            score.notes[2].start == score.notes[3].start,
        "simultaneous notes retain their order in the chart");
  if (score.notes.size() != 71 || std::abs(score.timeAt(96) - 500.) > .01 ||
      std::abs(score.timeAt(384) - 1500.) > .01 ||
      std::abs(score.tickAt(1500.) - 384.) > .01)
    throw std::runtime_error("C2S duration and inverse tempo mapping");
  chu::Song sample{};
  sample.title = L"Preview Test";
  sample.levels[3] = L"12";
  sample.charts[3] = work / L"test_03.c2s";
  sample.levels[0] = L"4";
  sample.levels[2] = L"9";
  sample.charts[0] = work / L"test_00.c2s";
  sample.charts[2] = sample.charts[0];
  sample.designers[2] = L"XML only";
  sample.designers[3] = L"not the chart creator";
  saveText(sample.charts[0], "CREATOR\t\n" + content);
  saveText(sample.charts[3], "CREATOR\tSample 作譜\n" + content);
  auto linked = Chart::parse(
      "BPM\t0\t0\t123001.547\nSLC\t0\t0\t-"
      "2\t4\t48\t6\t4\nSLD\t0\t48\t6\t4\t48\t12\t4\n");
  check(linked.notes.size() == 2 && linked.notes[0].head &&
            !linked.notes[1].head && linked.notes.back().tail,
        "slide continuation");
  rejects([] { Chart::parse("BPM\t0\t0\t0\nTAP\t0\t0\t2\t2\n"); }, "zero BPM");
  rejects([] { Chart::parse("BPM\t0\t0\t120\nTAP\t0\t0\t?\t2\n"); },
          "invalid key location");

  verifyPreview(&host, sample, 3, 1500, "build/views/synthetic");
  std::cout << "C2S and preview OK\n";
}
}  // namespace chu::tests
