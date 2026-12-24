#include "features/constants/constants.h"
#include "ui/ui.h"
#include <QPainter>
#include <QPainterPath>
#include <cmath>

namespace chu::constants {
namespace {
struct Slot {
  QRect cover, number;
  QPoint paper, ink;
  std::vector<QPoint> accents;
};
// The number area never overlaps the probes. A previously drawn number
// can therefore be present in the next frame without affecting recognition.
const Slot center{{810, 392, 300, 300},
                  {765, 706, 72, 59},
                  {768, 688},
                  {777, 694},
                  {{788, 490}}};
Slot side(int x) {
  // ULTIMA has red diagonal stripes across the top right and bottom left.
  // Sample the top, upper left and lower right portions of the frame.
  return {{x + 41, 490, 210, 210},
          {x + 10, 710, 50, 41},
          {x + 12, 697},
          {x + 18, 701},
          {{x + 105, 479},
           {x + 180, 479},
           {x + 16, 518},
           {x + 22, 564},
           {x + 273, 624},
           {x + 264, 652},
           {x + 272, 680}}};
}
const Slot nearby[] = {side(76), side(386), side(1242), side(1552)};
const Slot track{{1373, 51, 116, 116},
                 {1753, 63, 92, 54},
                 {1758, 51},
                 {1774, 51},
                 {{1637, 51}}};

bool isReadyScreen(const QImage& crop) {
  auto sample = [&](int x, int y) {
    return crop.pixelColor(QPoint(x, y) - selectionArea.topLeft());
  };
  // GAME START fades all the way through the jacket. The lower strips of
  // DETAILED SETTINGS and FAVORITE SETTING stay purple and orange throughout.
  // Probe both margins, away from their white speed and count boxes.
  auto panel = [&](int x, int minHue, int maxHue) {
    int hits = 0;
    for (int dx : {30, 262})
      for (int y : {719, 741, 758}) {
        const QColor c = sample(x + dx, y);
        if (c.saturation() >= 90 && c.value() >= 100 && c.hue() >= minHue &&
            c.hue() <= maxHue)
          ++hits;
      }
    return hits >= 4;
  };
  if (panel(1241, 258, 295) && panel(1551, 19, 49)) return true;

  // Retain the opaque banner check when the settings panels are obscured.
  int hits = 0;
  for (int x : {772, 1148})
    for (int y : {555, 606, 654}) {
      const QColor c = sample(x, y);
      if (c.green() >= 65 && c.green() <= 220 && c.saturation() < 105 &&
          c.green() >= c.red() - 6 && c.green() >= c.blue() - 6)
        ++hits;
    }
  return hits >= 5;
}

int difficulty(QColor color) {
  const int hue = color.hue();
  if (color.value() < 55 && color.saturation() < 110) return 4;  // ULTIMA
  if (color.saturation() < 110 || color.value() < 80) return -1;
  if (hue >= 82 && hue <= 153) return 0;
  if (hue >= 19 && hue <= 46) return 1;
  if (hue <= 9 || hue >= 353) return 2;
  if (hue >= 259 && hue <= 294) return 3;
  return -1;
}
}  // namespace

Index::Signature Index::fingerprint(const QImage& cover, int light) {
  // Ignore the frame, NEW ribbon and bottom banner of challenge songs.
  int w = cover.width(), h = cover.height();
  auto grid = cover
                  .copy(qRound(w * .08), qRound(h * .08), qRound(w * .84),
                        qRound(h * .66))
                  .scaled(8, 6, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                  .convertToFormat(QImage::Format_RGB32);
  Signature result{};
  size_t k = 0;
  for (int y = 0; y < 6; ++y) {
    for (int x = 0; x < 8; ++x) {
      auto c = grid.pixel(x, y);
      for (int value : {qRed(c), qGreen(c), qBlue(c)})
        result[k++] = uint8_t(std::min(255, (value * 247 + light / 2) / light));
    }
  }
  return result;
}
void Index::add(const QImage& cover, int id, const std::array<W, 6>& constants) {
  if (cover.width() < 16 || cover.height() < 16) return;
  entries.push_back({fingerprint(cover, 247), id, constants});
}
std::vector<Index::Source> Index::sources(std::span<const Song> songs) {
  std::vector<Source> result;
  result.reserve(songs.size());
  for (const auto& song : songs)
    if (!song.jacket.empty())
      result.push_back({song.jacket, song.id, song.constants});
  return result;
}
Index::Index(std::span<const Source> songs, std::stop_token stop) {
  entries.reserve(songs.size());
  for (const auto& song : songs) {
    if (stop.stop_requested()) return;
    try {
      add(readJacket(song.jacket), song.id, song.constants);
    } catch (const std::runtime_error&) {
      // Missing or malformed add-on jackets cannot be identified.
    }
  }
}
const Index::Entry* Index::match(const Signature& key, int chart,
                                 bool ready) const {
  // Reject unsupported layouts and ties. A missed match leaves the native
  // level intact, whereas a guessed constant would be misleading.
  // The top three grid rows end at 41% of the cover, safely above the
  // start banner. Require a closer match with this smaller sample.
  constexpr size_t rowBytes = 8 * 3;
  const size_t used = ready ? 3 * rowBytes : key.size();
  const int limit = int(used) * (ready ? 16 * 16 : 21 * 21);
  const Entry* winner = nullptr;
  int best = limit, runnerUp = 2 * limit;
  for (const auto& entry : entries) {
    if (entry.values[chart].empty()) continue;
    int score = 0;
    for (size_t k = 0; k < used; k += rowBytes) {
      for (size_t j = k; j < k + rowBytes; ++j) {
        int delta = int(entry.pixels[j]) - key[j];
        score += delta * delta;
      }
      if (score >= runnerUp) break;
    }
    if (score < best) {
      runnerUp = best;
      best = score;
      winner = &entry;
    } else if (score < runnerUp)
      runnerUp = score;
  }
  return winner && runnerUp > best * 1.45 + int(used) * 9 ? winner : nullptr;
}
Labels Index::scan(TrackState& state,
                   const std::function<QImage(QRect)>& read) const {
  auto labels = detect(read(trackArea), trackArea, &state);
  // During play the lane moves constantly. Only read the small TRACK card,
  // including while transitioning to results, never the lane underneath it.
  if (state.visible()) return labels;
  return detect(read(selectionArea), selectionArea);
}
Labels Index::detect(const QImage& crop, const QRect& area,
                     TrackState* state) const {
  Labels labels;
  if (crop.size() != area.size() ||
      (area != selectionArea && area != trackArea)) {
    if (state) *state = {};
    return labels;
  }
  const bool ready = area == selectionArea && isReadyScreen(crop);
  TrackState next;
  auto scan = [&](const Slot& slot) {
    auto sample = [&](QPoint p) { return crop.pixelColor(p - area.topLeft()); };
    const QColor paper = sample(slot.paper);
    int light = paper.red();
    int ink = 255;
    for (int x = -2; x <= 2; ++x)
      ink = std::min(ink, sample(slot.ink + QPoint(x, 0)).red());
    if (light < 145 || std::abs(paper.green() - light) > 16 ||
        light - paper.blue() < 6 || light - paper.blue() > 40 ||
        ink > light * 2 / 3)
      return;
    // Require a strict majority, counting unreadable probes against it.
    std::array<size_t, 5> votes{};
    int chart = -1;
    for (auto point : slot.accents) {
      const int candidate = difficulty(sample(point));
      if (candidate >= 0 && ++votes[candidate] > slot.accents.size() / 2) {
        chart = candidate;
        break;
      }
    }
    if (chart < 0) return;
    const auto key =
        fingerprint(crop.copy(slot.cover.translated(-area.topLeft())), light);
    const bool tracking = area == trackArea && state;
    if (tracking && chart == state->difficulty && key == state->cover) {
      // Only the jacket and difficulty identify the chart. Changes in
      // combo, score, track number or the drawn digits don't affect it.
      next = *state;
      if (next.level) {
        next.level->light = light;
        labels.push_back(*next.level);
      }
      return;
    }
    if (const auto* found = match(key, chart, ready))
      labels.push_back({slot.number,
                        QString::fromStdWString(found->values[chart]),
                        found->id, chart, light});
    if (tracking) {
      next.cover = key;
      next.difficulty = chart;
      if (!labels.empty()) next.level = labels.front();
    }
  };
  if (area == trackArea)
    scan(track);
  else {
    scan(center);
    if (!ready)
      for (const auto& slot : nearby) scan(slot);
  }
  if (state) *state = std::move(next);
  return labels;
}
void paint(QPainter& painter, const QRect& rect, const Label& label) {
  painter.save();
  painter.setRenderHint(QPainter::Antialiasing);
  const qreal scale = std::min(1., label.light / 247.);
  auto tone = [scale](int r, int g, int b) {
    return QColor(qRound(r * scale), qRound(g * scale), qRound(b * scale));
  };
  QLinearGradient bg(rect.topLeft(), rect.bottomRight());
  bg.setColorAt(0, tone(17, 52, 70));
  bg.setColorAt(.5, tone(9, 35, 47));
  bg.setColorAt(1, tone(22, 55, 73));
  painter.fillRect(rect, bg);
  QFont font("Arial");
  font.setBold(true);
  font.setPixelSize(std::max(10, qRound(rect.height() * .81)));
  font.setHintingPreference(QFont::PreferNoHinting);
  // Fit against the original full-size string, so the integer and decimal
  // point retain the same size even in the narrower selection badges.
  const QFontMetricsF metrics(font);
  const qreal fit =
      std::min(1., (rect.width() - 2.) / metrics.horizontalAdvance(label.text));
  const auto dot = label.text.indexOf('.');
  const QString whole = dot < 0 ? label.text : label.text.left(dot + 1);
  QPainterPath digits;
  digits.addText(0, 0, font, whole);
  if (dot >= 0 && dot + 1 < label.text.size()) {
    constexpr qreal fractionScale = .55;
    QPainterPath fraction;
    fraction.addText(0, 0, font, label.text.mid(dot + 1));
    fraction =
        QTransform::fromScale(fractionScale, fractionScale).map(fraction);
    // Align actual ink edges. Font baselines alone leave rounded digits
    // a little lower than flat ones.
    fraction.translate(
        metrics.horizontalAdvance(whole),
        digits.boundingRect().bottom() - fraction.boundingRect().bottom());
    digits.addPath(fraction);
  }
  painter.translate(QRectF(rect).center());
  painter.scale(fit, 1.);
  painter.translate(-digits.boundingRect().center());
  painter.fillPath(digits, tone(250, 245, 228));
  painter.restore();
}
}  // namespace chu::constants
