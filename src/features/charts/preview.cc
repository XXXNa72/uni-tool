#include "ui/widgets.h"
#include "features/charts/chart.h"
#include "features/charts/difficulty_colors.h"
#include "ui/theme.h"
#include <QAbstractScrollArea>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QShortcut>
#include <QTimer>
#include <algorithm>
#include <array>
#include <functional>
#include <iterator>
#include <map>
#include <vector>
#include <QScrollBar>
#include <QElapsedTimer>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QScreen>
#include <QSlider>
#include <QToolTip>
#include <QSignalBlocker>
#include <cmath>

namespace chu {
using namespace ui;
namespace {
const char* difficulties[] = {"BASIC",  "ADVANCED", "EXPERT",
                              "MASTER", "ULTIMA",   "WORLD'S END"};
const char* grades[] = {"JUSTICE CRITICAL", "JUSTICE", "ATTACK"};
const char* gradeColors[] = {"#ffdc42", "#ff5354", "#43db77"};
QString bpmText(double bpm) {
  auto text = QString::number(bpm, 'f', 3);
  while (text.endsWith('0')) text.chop(1);
  if (text.endsWith('.')) text.chop(1);
  return text;
}
QString divisionText(const Onset& onset) {
  if (!onset.numerator) return QStringLiteral("0");
  return QString::number(onset.numerator) + '/' +
         QString::number(onset.denominator);
}
QString stamp(double milliseconds) {
  const int t = std::max(0, qRound(milliseconds));
  return QString("%1:%2.%3")
      .arg(t / 60000, 2, 10, QChar('0'))
      .arg(t / 1000 % 60, 2, 10, QChar('0'))
      .arg(t % 1000, 3, 10, QChar('0'));
}
struct Options {
  bool show = true;
  bool divisions = true;
  int columns = 0;
  std::array<bool, 3> enabled{true, true, true};
  TimingLimits limits = defaultLimits;
  // The editor shows 3 decimals. Restore exact 2F and 4F values after rounding
  // so an 8F gap never produces a microscopic green stripe (likewise 4F/red).
  void setLimits(TimingLimits bound) {
    for (size_t i = 0; i < bound.size(); ++i) {
      if (std::abs(bound[i] - defaultLimits[i]) < .0005)
        bound[i] = defaultLimits[i];
    }
    if (bound[0] >= 1 && bound[0] < bound[1] && bound[1] < bound[2] &&
        bound[2] <= 250)
      limits = bound;
  }
  void load(const Path& path) {
    if (!fileExists(path)) return;
    try {
      Ini ini{readText(path, 4096)};
      show = ini.get("view", "windows", "1") != "0";
      divisions = ini.get("view", "divisions", "1") != "0";
      auto col = ini.get("view", "columns", "0");
      if (col == "12" || col == "6" || col == "3") columns = std::stoi(col);
      for (int i = 0; i < 3; ++i)
        enabled[i] = ini.get("view", "grade" + std::to_string(i), "1") != "0";
      auto bound = limits;
      for (int i = 0; i < 3; ++i)
        bound[i] = std::stod(ini.get("view", "ms" + std::to_string(i),
                                     std::to_string(limits[i])));
      setLimits(bound);
    } catch (const std::exception&) {
    }
  }
  void save(const Path& path) const {
    Ini ini;
    ini.set("view", "windows", show ? "1" : "0");
    ini.set("view", "divisions", divisions ? "1" : "0");
    ini.set("view", "columns", std::to_string(columns));
    for (int i = 0; i < 3; ++i) {
      ini.set("view", "grade" + std::to_string(i), enabled[i] ? "1" : "0");
      ini.set("view", "ms" + std::to_string(i), std::to_string(limits[i]));
    }
    saveText(path, ini.text);
  }
};
struct Strip {
  int first = 0, last = 0;
  double begin = 0, end = 0;
  QRectF rect;
  double y(double ms) const {
    return rect.bottom() -
           (ms - begin) * rect.height() / std::max(.001, end - begin);
  }
  double time(double yPos) const {
    return begin + (rect.bottom() - yPos) * (end - begin) / rect.height();
  }
  QRectF key(double left, double w, double ms, double height) const {
    const double unit = rect.width() / 16.,
                 gap = std::min({1., w * unit * .055, rect.width() * .006});
    return {rect.left() + left * unit + gap, y(ms) - height / 2.,
            w * unit - 2 * gap, height};
  }
};
class ScoreView final : public QAbstractScrollArea {
  const Chart& chart;
  const Options& opt;
  QPixmap cache;
  std::vector<JudgmentBand> bands;
  int firstTick = 0, perStrip = 0, count = 0, visible = 0;
  double gutter = 0;
  double current = 0;
  std::vector<Strip> strips;
  bool dragging = false;
  int columnAt(double ms) const {
    if (!count) return 0;
    return int(std::clamp((chart.tickAt(ms) - firstTick + .00001) / perStrip,
                          0., double(count - 1)));
  }
  void arrange() {
    if (chart.notes.empty() || viewport()->height() < 30 ||
        viewport()->width() < 20)
      return;
    const double available = viewport()->width() - 12.;
    int requested = opt.columns ? opt.columns : count;
    visible = std::clamp(requested, 1, count);
    auto* slider = horizontalScrollBar();
    slider->setPageStep(visible);
    slider->setRange(0, count - visible);
    const double pitch = available / visible;
    // Keep the lane geometry fixed when the labels are toggled. At overview
    // scale the track takes priority and exact values remain available on hover.
    gutter = pitch >= 160 ? 38 : pitch >= 68 ? 32 : 0;
    const double gap = gutter ? 5. : std::min(pitch * .30, 16.);
    const double h = std::max(10., viewport()->height() - 45.);
    const double bottom = viewport()->height() - 23.;
    strips.clear();
    for (int c = 0; c < visible; ++c) {
      int index = slider->value() + c;
      int start = firstTick + index * perStrip;
      int end = std::min(
          start + perStrip,
          std::max(chart.lastTick + chart.resolution / 8, firstTick + 1));
      double a = chart.timeAt(start), b = chart.timeAt(end);
      // Reserve the largest configurable half-window at either edge.
      // Toggling the overlay must not move any notes.
      if (index == 0) a = std::min(a, chart.firstMs - 250.);
      if (index + 1 == count) b = std::max(b, chart.lastMs + 250.);
      b = std::max(a + .001, b);
      double height = h * std::clamp((b - a) / typical, .15, 1.);
      strips.push_back({start, end, a, b,
                        QRectF(6 + c * pitch + gap / 2 + gutter, bottom - height,
                               pitch - gap - gutter, height)});
    }
  }
  double typical = 1;
  void drawDivisions(QPainter& p, const Strip& s) const {
    if (!opt.divisions || !gutter) return;
    p.save();
    const double edge = s.rect.left();
    p.fillRect(QRectF(edge - gutter, s.rect.top(), gutter, s.rect.height()),
               QColor("#141e30"));
    auto font = p.font();
    font.setPixelSize(gutter >= 38 ? 11 : 10);
    font.setWeight(QFont::DemiBold);
    p.setFont(font);
    const auto metrics = p.fontMetrics();
    const double height = metrics.height();
    // Font line height includes space for accents and descenders. Only the
    // digits need clearance here, especially on consecutive sixteenths.
    const double spacing = metrics.tightBoundingRect("0123456789").height() + 2.;
    double previous = s.rect.bottom() + spacing;
    auto it = std::ranges::lower_bound(chart.onsets, s.begin, {}, &Onset::ms);
    for (; it != chart.onsets.end() && it->ms < s.end; ++it) {
      const double y = s.y(it->ms);
      const auto d = it->denominator;
      const QColor color(d <= 4 ? "#f1f5ff" : d == 8 ? "#89d7ff"
                         : d == 16 ? "#ccb2ff" : "#ffd18c");
      p.fillRect(QRectF(edge - 3, y - .6, 3, 1.2), color);
      if (previous - y < spacing) continue;
      const auto text = divisionText(*it);
      if (metrics.horizontalAdvance(text) > gutter - 3) continue;
      p.setPen(color);
      p.drawText(QRectF(edge - gutter, y - height / 2, gutter - 3, height),
                 Qt::AlignCenter, text);
      previous = y;
    }
    p.restore();
  }
  const Onset* nearestOnset(double ms, const Strip* strip) const {
    auto it = std::ranges::lower_bound(chart.onsets, ms, {}, &Onset::ms);
    // A judgment band can cross a column boundary. For the label gutter,
    // however, only consider the onsets drawn in this column.
    const Onset* best = nullptr;
    auto consider = [&](const Onset& onset) {
      if (strip && (onset.ms < strip->begin || onset.ms >= strip->end)) return;
      if (!best || std::abs(onset.ms - ms) < std::abs(best->ms - ms))
        best = &onset;
    };
    if (it != chart.onsets.end()) consider(*it);
    if (it != chart.onsets.begin()) consider(*std::prev(it));
    return best;
  }
  void guide(QPainter& p, const Strip& s, int index) {
    auto rect = s.rect;
    p.fillRect(rect, QColor("#1c2639"));
    const double unit = rect.width() / 16.;
    if (unit >= 1.7) {
      for (int j = 0; j < 16; j += 4)
        p.fillRect(
            QRectF(rect.x() + unit * j, rect.y(), 2 * unit, rect.height()),
            QColor("#202d42"));
      for (int j = 1; j < 16; ++j) {
        if (j % 2 && unit < 6) continue;
        p.setPen(QPen(QColor(j % 4 == 0 ? "#3d506b" : "#2b3a51"),
                      j == 8 ? 1.2 : .65));
        double x = rect.x() + unit * j;
        p.drawLine(QPointF(x, rect.top()), QPointF(x, rect.bottom()));
      }
    }
    for (size_t m = 0; m < chart.meters.size(); ++m) {
      auto& meter = chart.meters[m];
      int stop = m + 1 < chart.meters.size()
                     ? std::min(s.last, chart.meters[m + 1].tick)
                     : s.last;
      if (stop < s.first || meter.tick > stop) continue;
      double beat = double(chart.resolution) / meter.unit;
      int j = std::max(0, int(std::ceil((s.first - meter.tick) / beat)));
      for (int guard = 0; guard < 128; ++guard, ++j) {
        double tick = meter.tick + j * beat;
        if (tick > stop) break;
        bool bar = j % meter.beats == 0;
        double y = s.y(chart.timeAt(tick));
        p.setPen(QPen(QColor(bar ? "#72839b" : "#43536c"), bar ? 1. : .6,
                      bar ? Qt::SolidLine : Qt::DashLine));
        p.drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y));
      }
    }
    int skip = std::max(1, int(std::ceil(36. / (rect.width() + 3))));
    if (index % skip == 0) {
      p.setPen(QColor("#d8e3f1"));
      auto num =
          QString::number((s.first + chart.resolution / 8) / chart.resolution);
      p.drawText(QRectF(rect.center().x() - 24, rect.bottom() + 2, 48, 18),
                 Qt::AlignCenter, num);
    }
    if (rect.width() > 67) {
      p.setPen(QColor("#e3eafa"));
      p.drawText(QRectF(rect.left() - 3, 1, rect.width() + 6, 19),
                 Qt::AlignCenter, stamp(s.begin).left(5));
    }
  }
  // AIR-HOLD has a faint lane-wide body and a darker narrow spine.
  void airTrail(QPainter& p, const QRectF& start, const QRectF& end) const {
    auto stripe = [&](double ratio, QColor color) {
      const auto half = [ratio](double width) {
        return .5 * std::min(width, std::max(.9, width * ratio));
      };
      const double a = half(start.width()), b = half(end.width());
      const auto x = start.center(), y = end.center();
      QPolygonF shape;
      shape << x - QPointF(a, 0) << x + QPointF(a, 0) << y + QPointF(b, 0)
            << y - QPointF(b, 0);
      p.setBrush(color);
      p.drawPolygon(shape);
    };
    p.setPen(Qt::NoPen);
    stripe(1., QColor(64, 194, 117, 20));
    stripe(.20, QColor(12, 124, 71, 112));
  }
  // The pink action at an AIR-HOLD endpoint is distinct from a downward AIR.
  enum class AirMark { Up, Down, Action };
  void airMark(QPainter& p, const Strip& s, double ms, double left,
               double width, AirMark mark, int direction = 0) const {
    if (ms < s.begin || ms >= s.end) return;
    const QRectF k = s.key(left, width, ms, 0);
    const double span = k.width();
    const double height =
        std::clamp(std::min(span * .39, s.rect.width() * .094), 2.15, 16.);
    const double w = std::min({span, std::max(1.5, span * .62), height * 2.2});
    const double x = k.center().x(), base = k.center().y();
    const double top = base - height;
    const bool up = mark == AirMark::Up;
    const QColor face = up ? QColor("#8cf9b3") : QColor("#ff82b8");
    p.setPen(Qt::NoPen);
    // Keep the underlying TAP/HOLD/SLIDE visible at the time anchor.
    p.fillRect(QRectF(k.left(), top, span, height),
               QColor(face.red(), face.green(), face.blue(), 24));
    QLinearGradient fill(0, top, 0, base);
    fill.setColorAt(0, face.lighter(108));
    fill.setColorAt(1, face);
    p.setBrush(fill);
    if (mark == AirMark::Action) {
      const double h = std::clamp(height * .47, 1.1, 7.);
      p.drawRoundedRect(QRectF(x - w / 2, base - height * .89, w, height * .89),
                        height * .09, height * .09);
      p.drawRoundedRect(QRectF(k.left(), base - h / 2, span, h), h / 2, h / 2);
      return;
    }
    const double lean = direction * std::min((span - w) * .48, w * .26);
    const double flat = up ? base : top;
    const double point = up ? top : base;
    const double shoulder = flat + (point - flat) * .58;
    QPolygonF arrow;
    arrow << QPointF(x - w * .5 - lean, flat)
          << QPointF(x + w * .5 - lean, flat)
          << QPointF(x + w * .5 + .35 * lean, shoulder)
          << QPointF(x + lean, point)
          << QPointF(x - w * .5 + .35 * lean, shoulder);
    if (height > 6.)
      p.setPen(QPen(QColor(9, 31, 37, 105), .75, Qt::SolidLine, Qt::RoundCap,
                    Qt::RoundJoin));
    p.drawPolygon(arrow);
  }
  void ribbon(QPainter& p, const Strip& s, const ChartNote& n) {
    if (n.end <= n.start) return;
    QColor shade;
    switch (n.kind) {
      case Kind::Slide:
        shade = QColor("#21dfec");
        break;
      case Kind::Hold:
        shade = QColor("#f6ad5f");
        break;
      case Kind::AirHold:
        airTrail(p, s.key(n.left, n.width, n.ms, 0),
                 s.key(n.toLeft, n.toWidth, n.endMs, 0));
        return;
      case Kind::AirLine:
        shade = QColor("#9faae6");
        break;
      default:
        return;
    }
    auto head = s.key(n.left, n.width, n.ms, 0);
    auto tail = s.key(n.toLeft, n.toWidth, n.endMs, 0);
    QPolygonF poly;
    poly << head.topLeft() << head.topRight() << tail.topRight()
         << tail.topLeft();
    const bool air = n.kind == Kind::AirLine;
    shade.setAlpha(air ? 40 : 187);
    p.setBrush(shade);
    p.setPen(Qt::NoPen);
    p.drawPolygon(poly);
    if (s.rect.width() > 50) {
      shade.setAlpha(air ? 145 : 240);
      p.setPen(QPen(shade, .85));
      p.drawLine(head.topLeft(), tail.topLeft());
      p.drawLine(head.topRight(), tail.topRight());
      if (n.tail && n.kind != Kind::AirLine) {
        p.setPen(QPen(shade, 2));
        p.drawLine(tail.topLeft(), tail.topRight());
      }
    }
  }
  // Paint and hit-test the same clipped pieces. Apply the key inset only
  // at its original edges, never between two parts of the same JC window.
  template <class Callback>
  void forBands(const Strip& s, double from, double to,
                Callback callback) const {
    if (!opt.show) return;
    auto it =
        std::lower_bound(bands.begin(), bands.end(), from - opt.limits.back(),
                         [this](const JudgmentBand& b, double ms) {
                           return chart.notes[b.noteIndex].ms < ms;
                         });
    for (; it != bands.end(); ++it) {
      const auto& band = *it;
      const auto& n = chart.notes[band.noteIndex];
      if (n.ms > to + opt.limits.back()) break;
      if (!opt.enabled[band.grade] || band.endMs < from || band.beginMs > to)
        continue;
      const auto key = s.key(n.left, n.width, n.ms, 0);
      const auto unit = s.rect.width() / 16.;
      const double left =
          std::max(key.left(), s.rect.left() + band.left * unit);
      const double right =
          std::min(key.right(), s.rect.left() + band.right * unit);
      const double top = s.y(band.endMs);
      if (left < right)
        callback(band.grade, n.ms,
                 QRectF(left, top, right - left, s.y(band.beginMs) - top));
    }
  }
  void head(QPainter& p, const Strip& s, const ChartNote& n) {
    if (!n.head || n.kind == Kind::AirLine || n.kind == Kind::Air ||
        n.kind == Kind::AirHold)
      return;
    // Keep the key itself thin enough for both sides of the gold band to be
    // visible.
    const double msScale = s.rect.height() / std::max(.001, s.end - s.begin);
    double h =
        std::clamp(std::min(s.rect.width() * .055, msScale * 33.), 1.15, 6.);
    auto k = s.key(n.left, n.width, n.ms, h);
    QColor color("#fb566f");
    if (n.kind == Kind::Critical || n.ex)
      color = QColor("#ffdd51");
    else if (n.kind == Kind::Mine)
      color = QColor("#9caabd");
    else if (n.kind == Kind::Flick)
      color = QColor("#c68cfc");
    else if (n.kind == Kind::Hold)
      color = QColor("#ffc481");
    else if (n.kind == Kind::Slide)
      color = QColor("#5eeeff");
    if (h <= 2.5) {
      p.fillRect(k, color);
      return;
    }
    p.setPen(Qt::NoPen);
    p.setBrush(color);
    p.drawRoundedRect(k, 1.4, 1.4);
    p.setPen(QPen(color.lighter(148), .9));
    p.drawLine(k.topLeft() + QPointF(1, .5), k.topRight() + QPointF(-1, .5));
    if (n.kind == Kind::Flick && k.width() > 14) {
      p.setPen(QPen(Qt::white, 1.2));
      auto center = k.center();
      for (int d : {-1, 1}) {
        auto pt = center + QPointF(5 * d, 0);
        p.drawLine(pt, center + QPointF(2 * d, -2));
        p.drawLine(pt, center + QPointF(2 * d, 2));
      }
    }
  }

  void renderColumns() {
    arrange();
    const auto scale = viewport()->devicePixelRatioF();
    cache = QPixmap(viewport()->size() * scale);
    cache.setDevicePixelRatio(scale);
    cache.fill(QColor("#626e7f"));
    QPainter p(&cache);
    QFont f("Segoe UI");
    f.setPixelSize(11);
    p.setFont(f);
    p.setRenderHint(QPainter::Antialiasing);
    int index = horizontalScrollBar()->value();
    for (auto& s : strips) {
      guide(p, s, index++);
      drawDivisions(p, s);
      p.save();
      p.setClipRect(s.rect);
      std::vector<const ChartNote*> nearby;
      for (auto& n : chart.notes) {
        if (n.ms > s.end + opt.limits[2]) break;
        if (n.endMs < s.begin - opt.limits[2]) continue;
        nearby.push_back(&n);
        ribbon(p, s, n);
      }
      forBands(s, s.begin, s.end, [&p](int grade, double, const QRectF& rect) {
        QColor tint(gradeColors[grade]);
        tint.setAlpha(grade == 0 ? 159 : grade == 1 ? 139 : 115);
        p.fillRect(rect, tint);
      });
      for (auto* n : nearby) head(p, s, *n);
      // Draw all air symbols above ground keys, regardless of C2S row order.
      for (auto* n : nearby) {
        if (n->kind != Kind::AirHold) continue;
        if (n->head) airMark(p, s, n->ms, n->left, n->width, AirMark::Up);
        if (n->tail)
          airMark(p, s, n->endMs, n->toLeft, n->toWidth, AirMark::Action);
      }
      for (auto* n : nearby) {
        if (n->kind == Kind::Air && n->head)
          airMark(p, s, n->ms, n->left, n->width,
                  n->ex ? AirMark::Down : AirMark::Up, n->direction);
      }
      p.restore();
    }
  }
  void choose(QPointF pt) {
    for (auto& s : strips) {
      if (opt.divisions && pt.x() >= s.rect.left() - gutter &&
          pt.x() < s.rect.left()) {
        const auto* onset = nearestOnset(s.time(pt.y()), &s);
        if (onset && seek && std::abs(s.y(onset->ms) - pt.y()) <= 7)
          seek(onset->ms);
        return;
      }
      if (pt.x() < s.rect.left() - 2 || pt.x() > s.rect.right() + 2) continue;
      if (seek) seek(std::clamp(s.time(pt.y()), s.begin, s.end));
      return;
    }
  }

 protected:
  void resizeEvent(QResizeEvent* e) override {
    QAbstractScrollArea::resizeEvent(e);
    invalidate();
  }
  void scrollContentsBy(int, int) override { invalidate(); }
  void paintEvent(QPaintEvent*) override {
    QPainter p(viewport());
    if (chart.notes.empty()) {
      p.fillRect(viewport()->rect(), QColor("#283449"));
      p.setPen(Qt::white);
      p.drawText(viewport()->rect().adjusted(20, 20, -20, -20),
                 Qt::AlignCenter | Qt::TextWordWrap, error);
      return;
    }
    if (cache.isNull()) renderColumns();
    p.drawPixmap(0, 0, cache);
    int i = columnAt(current) - horizontalScrollBar()->value();
    if (i < 0 || i >= int(strips.size())) return;
    auto& strip = strips[i];
    auto r = strip.rect;
    const double y = std::clamp(strip.y(current), r.top(), r.bottom());
    const auto accent = QApplication::palette().color(QPalette::Highlight);
    p.setPen(QPen(accent.lighter(160), 1.35));
    p.drawRect(r.adjusted(-1, -1, 1, 1));
    p.setPen(QPen(accent, 3.5));
    p.drawLine(QPointF(r.left() - 3, y), QPointF(r.right() + 3, y));
    p.setPen(QPen(Qt::white, 1));
    p.drawLine(QPointF(r.left() - 2, y), QPointF(r.right() + 2, y));
  }
  void mousePressEvent(QMouseEvent* e) override {
    if (e->button() == Qt::LeftButton) {
      dragging = true;
      choose(e->position());
    }
  }
  void mouseReleaseEvent(QMouseEvent*) override { dragging = false; }
  void mouseDoubleClickEvent(QMouseEvent* e) override {
    if (e->button() == Qt::LeftButton) {
      choose(e->position());
      if (zoom) zoom();
    }
  }
  void mouseMoveEvent(QMouseEvent* e) override {
    if (dragging) {
      choose(e->position());
      return;
    }
    for (auto& s : strips) {
      auto pt = e->position();
      if (!s.rect.adjusted(opt.divisions ? -gutter : 0, 0, 0, 0).contains(pt))
        continue;
      double ms = s.time(pt.y());
      const QString at = stamp(ms) + "  ·  BPM " + bpmText(chart.bpmAt(ms));
      auto hint = at;
      double nearest = opt.limits.back() + 1;
      int tier = 3;
      double target = ms;
      forBands(s, ms, ms, [&](int grade, double center, const QRectF& rect) {
        if (!rect.contains(pt)) return;
        const double dt = ms - center, distance = std::abs(dt);
        if (distance > nearest || (distance == nearest && grade >= tier))
          return;
        tier = grade;
        target = center;
        nearest = distance;
        hint = at + "  ·  " + QString(grades[tier]) + "  " +
               (dt < 0 ? "−" : "+") + QString::number(nearest, 'f', 1) + " ms";
      });
      if (opt.divisions) {
        const auto* onset = nearestOnset(target, tier == 3 ? &s : nullptr);
        if (onset && (tier != 3 || std::abs(s.y(onset->ms) - pt.y()) <= 7))
          hint += QString("\n落点 %1  ·  小节位置 %2")
                      .arg(stamp(onset->ms), divisionText(*onset));
      }
      QToolTip::showText(e->globalPosition().toPoint(), hint, viewport());
      return;
    }
    QToolTip::hideText();
  }
  void wheelEvent(QWheelEvent* e) override {
    const int delta =
        e->angleDelta().y() ? e->angleDelta().y() : e->angleDelta().x();
    auto bar = horizontalScrollBar();
    if (delta == 0) {
      e->ignore();
      return;
    }
    if (bar->maximum() > 0)
      bar->setValue(bar->value() + (delta > 0 ? -1 : 1));
    else if (seek)
      seek(current + (delta > 0 ? -500 : 500));
    e->accept();
  }

 public:
  QString error;
  std::function<void(double)> seek;
  std::function<void()> zoom;
  ScoreView(const Chart& c, const Options& o) : chart(c), opt(o) {
    setObjectName("chartView");
    setFrameShape(QFrame::NoFrame);
    setMinimumSize(440, 230);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    viewport()->setMouseTracking(true);
    viewport()->setCursor(Qt::CrossCursor);
  }
  void invalidate() {
    cache = QPixmap();
    viewport()->update();
  }
  void rebuildBands() {
    bands = chart.judgmentBands(opt.limits);
    invalidate();
  }
  void setup() {
    strips.clear();
    if (chart.notes.empty()) {
      count = 0;
      horizontalScrollBar()->setRange(0, 0);
      invalidate();
      return;
    }
    firstTick =
        std::max(0, chart.firstTick / chart.resolution * chart.resolution -
                        chart.resolution / 8);
    perStrip = 2 * chart.resolution;
    count = std::max(
        1, (chart.lastTick + chart.resolution / 8 - firstTick + perStrip - 1) /
               perStrip);
    if (count > 500) {
      perStrip *= ((count + 499) / 500);
      count = std::max(1, (chart.lastTick + chart.resolution / 8 - firstTick +
                           perStrip - 1) /
                              perStrip);
    }
    std::vector<double> durations;
    for (int i = 0; i < count; ++i) {
      int t = firstTick + i * perStrip;
      durations.push_back(chart.timeAt(t + perStrip) - chart.timeAt(t));
    }
    std::sort(durations.begin(), durations.end());
    typical = std::max(1., durations[durations.size() * 9 / 10]);
    arrange();
    invalidate();
  }
  void position(double now, bool follow) {
    current = now;
    if (follow && count) {
      auto* bar = horizontalScrollBar();
      int c = columnAt(now);
      if (c < bar->value() || c >= bar->value() + visible)
        bar->setValue(c - visible / 3);
    }
    viewport()->update();
  }
};
class Overview : public QSlider {
  const Chart& chart;
  void jump(double x) {
    setValue(qRound(std::clamp(x / std::max(1, width()), 0., 1.) * maximum()));
  }

 public:
  explicit Overview(const Chart& c) : QSlider(Qt::Horizontal), chart(c) {
    setObjectName("timeline");
    setAccessibleName("谱面时间轴");
    setCursor(Qt::PointingHandCursor);
    setFixedHeight(33);
  }
  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    if (chart.notes.empty() || width() < 2) return;
    int tallest = std::max(
        1, *std::max_element(chart.density.begin(), chart.density.end()));
    double x = double(value()) * width() / std::max(1, maximum());
    double dx = width() / double(chart.density.size());
    const auto played = palette().color(QPalette::Highlight);
    const auto remaining = palette().color(QPalette::Mid);
    for (int i = 0; i < int(chart.density.size()); ++i) {
      double h = 2 + 26. * chart.density[i] / tallest;
      p.fillRect(QRectF(i * dx, height() - h - 2, std::max(1., dx - 1), h),
                 i * dx < x ? played : remaining);
    }
    p.fillRect(
        QRectF(std::clamp(x - 1, 0., double(width() - 2)), 0, 2, height()),
        palette().color(QPalette::Link));
  }
  void mousePressEvent(QMouseEvent* e) override {
    if (e->button() == Qt::LeftButton) {
      setSliderDown(true);
      jump(e->position().x());
    }
  }
  void mouseMoveEvent(QMouseEvent* e) override {
    if (isSliderDown()) jump(e->position().x());
  }
  void mouseReleaseEvent(QMouseEvent*) override { setSliderDown(false); }
};

class Preview final : public QDialog {
  const Song& song;
  Path file;
  Options opt;
  Chart chart;
  ScoreView* view = nullptr;
  Overview* timeline = nullptr;
  QLabel *timeLabel = nullptr, *stats = nullptr, *tempo = nullptr,
         *creator = nullptr, *tempoSpan = nullptr;
  QPushButton* play = nullptr;
  std::map<int, QPushButton*> levels, zooms;
  std::array<QPushButton*, 3> legend{};
  QTimer timer;
  QElapsedTimer clock;
  double current = 0, base = 0, speed = 1;
  int difficulty = -1;
  bool wasPlaying = false, modified = false;
  void setTime(double ms, bool follow = true) {
    if (chart.notes.empty()) return;
    current = std::clamp(ms, 0., chart.lastMs + 1000.);
    view->position(current, follow);
    QSignalBlocker guard(timeline);
    timeline->setValue(qRound(current));
    timeLabel->setText(stamp(current) + " / " + stamp(chart.lastMs + 1000));
    tempo->setText("BPM  " + bpmText(chart.bpmAt(current)));
  }
  void stop() {
    timer.stop();
    play->setText("播放");
    play->setIcon(symbol(0xe768, 16, Qt::white));
  }
  void togglePlay() {
    if (timer.isActive()) {
      stop();
      return;
    }
    if (chart.notes.empty()) return;
    if (current >= chart.lastMs + 999) setTime(0);
    base = current;
    clock.start();
    timer.start();
    play->setText("暂停");
    play->setIcon(symbol(0xe769, 16, Qt::white));
  }
  void step(int dir) {
    if (chart.onsets.empty()) return;
    stop();
    if (dir > 0) {
      auto it =
          std::ranges::upper_bound(chart.onsets, current + .5, {}, &Onset::ms);
      setTime(it == chart.onsets.end() ? chart.lastMs : it->ms);
    } else {
      auto it =
          std::ranges::lower_bound(chart.onsets, current - .5, {}, &Onset::ms);
      setTime(it == chart.onsets.begin() ? 0 : std::prev(it)->ms);
    }
  }
  void scale(int columns) {
    opt.columns = columns;
    modified = true;
    for (auto& entry : zooms) entry.second->setChecked(entry.first == columns);
    view->setup();
    view->position(current, true);
  }
  void selectChart(int index) {
    stop();
    bool keep = difficulty >= 0 && !chart.notes.empty();
    difficulty = index;
    for (auto& entry : levels) entry.second->setChecked(entry.first == index);
    try {
      chart = Chart::load(song.charts.at(index));
      view->rebuildBands();
      QString text = chart.judgments
                         ? QString("%1 个判定").arg(number(chart.judgments))
                         : QString("%1 条记录").arg(number(chart.notes.size()));
      if (chart.scrollEffects) text += "   ·   等时预览";
      if (chart.skipped)
        text += QString("   ·   跳过 %1 行").arg(chart.skipped);
      stats->setText(text);
      // The recording artist and each difficulty's chart designer are
      // independent.
      QString name = q(chart.creator).trimmed();
      if (name.isEmpty()) name = q(song.designers[index]).trimmed();
      creator->setText(name);
      creator->setToolTip(name);
      double slow = chart.tempos.front().bpm, fast = slow;
      for (const auto& t : chart.tempos) {
        if (t.tick > chart.lastTick) break;
        slow = std::min(slow, t.bpm);
        fast = std::max(fast, t.bpm);
      }
      tempoSpan->setText(
          slow == fast
              ? QString{}
              : QString("全曲 %1–%2").arg(bpmText(slow), bpmText(fast)));
      tempoSpan->setVisible(slow != fast);
      {
        QSignalBlocker block(timeline);
        timeline->setRange(0, qRound(chart.lastMs + 1000));
      }
      play->setEnabled(true);
      timeline->setEnabled(true);
      view->setup();
      setTime(keep ? current : chart.firstMs);
    } catch (const std::exception& e) {
      chart = Chart{};
      view->rebuildBands();
      timeline->update();
      view->error = QString::fromUtf8(e.what());
      view->setup();
      stats->setText("无法读取此难度");
      creator->clear();
      creator->setToolTip({});
      tempo->clear();
      tempoSpan->clear();
      tempoSpan->hide();
      timeLabel->clear();
      timeline->setEnabled(false);
      play->setEnabled(false);
    }
  }
  void updateLegend() {
    for (int i = 0; i < 3; ++i) {
      auto b = legend[i];
      b->setChecked(opt.enabled[i]);
      b->setEnabled(opt.show);
      QString tag = i == 0 ? "J-CRITICAL" : grades[i];
      b->setText(tag + "  ±" + QString::number(opt.limits[i], 'f', 1) + " ms");
      QPixmap swatch(11, 11);
      swatch.fill(opt.enabled[i] ? QColor(gradeColors[i])
                                 : palette().color(QPalette::Mid));
      b->setIcon(QIcon(swatch));
      b->setIconSize({11, 11});
    }
    view->invalidate();
  }
  void editRanges() {
    QDialog panel(this);
    panel.setWindowTitle("判定区间");
    panel.setMinimumWidth(366);
    auto layout = column(&panel, 18, 12);
    layout->addWidget(label("基础判定上限（毫秒）", "bold"));
    std::array<QDoubleSpinBox*, 3> limits{};
    for (int i = 0; i < 3; ++i) {
      auto h = row();
      auto l = label(grades[i], "bold");
      h->addWidget(l, 1);
      auto edit = new QDoubleSpinBox;
      edit->setRange(1, 250);
      edit->setDecimals(3);
      edit->setValue(opt.limits[i]);
      edit->setPrefix("± ");
      edit->setSuffix(" ms");
      edit->setMinimumSize(142, 32);
      h->addWidget(edit);
      limits[i] = edit;
      layout->addLayout(h);
    }
    auto hint = label(
        "纵连按两键时间中点裁切。\n红、绿裁整键，金色只裁重叠部分。EX "
        "键全程金色。",
        "muted");
    layout->addWidget(hint);
    auto buttons = row();
    buttons->addWidget(button("恢复参考值", [&] {
      for (int i = 0; i < 3; ++i) limits[i]->setValue(defaultLimits[i]);
    }));
    buttons->addStretch();
    buttons->addWidget(button("取消", [&] { panel.reject(); }));
    buttons->addWidget(button(
        "应用",
        [&] {
          if (limits[0]->value() >= limits[1]->value() ||
              limits[1]->value() >= limits[2]->value()) {
            hint->setText("请按从小到大的顺序输入三个上限。");
            return;
          }
          opt.setLimits(
              {limits[0]->value(), limits[1]->value(), limits[2]->value()});
          view->rebuildBands();
          modified = true;
          updateLegend();
          panel.accept();
        },
        0, "primary"));
    layout->addLayout(buttons);
    panel.exec();
  }

  bool dark = false;
  void applyTheme() {
    dark = isDarkTheme();
    setStyleSheet(themeStyleSheet() + R"CSS(
QPushButton#zoom {padding:0 10px;font-weight:600;}
QPushButton#zoom:checked {background:palette(highlight);border-color:palette(highlight);color:palette(highlighted-text);}
QPushButton#difficulty {padding:0 9px;font-size:12px;font-weight:600;}
QPushButton#grade {font-size:12px;padding:0 7px;}
QPushButton#grade:!checked {background:palette(alternate-base);}
QLabel#chartCreator, QLabel#currentBpm {font-size:14px;font-weight:600;}
QScrollBar:horizontal {height:12px;background:palette(alternate-base);margin:2px 0;border-radius:4px;}
QScrollBar::handle:horizontal {background:palette(mid);border-radius:4px;min-width:32px;}
QScrollBar::handle:horizontal:hover {background:palette(link);}
QScrollBar::sub-line:horizontal,QScrollBar::add-line:horizontal {width:0;}
QScrollBar::sub-page:horizontal,QScrollBar::add-page:horizontal {background:transparent;}
QLabel#clock {font-family:Consolas;font-size:14px;}
QLabel#tempoSpan {font-size:12px;}
QDoubleSpinBox {background:palette(base);border:1px solid palette(mid);border-radius:6px;padding:3px;}
QDoubleSpinBox:focus {border-color:palette(highlight);}
)CSS");
    for (const auto& [index, b] : levels)
      b->setStyleSheet(
          QString("QPushButton#difficulty {color:%1;} "
                  "QPushButton#difficulty:checked "
                  "{background:%1;color:palette(base);border-color:%1;}")
              .arg(difficultyInk(index)));
  }
  void changeEvent(QEvent* event) override {
    QDialog::changeEvent(event);
    if (event->type() == QEvent::PaletteChange && dark != isDarkTheme() &&
        timeline) {
      applyTheme();
      updateLegend();
    }
  }

 public:
  Preview(QWidget* parent, const Song& source, int preferred, const Path& local)
      : QDialog(parent), song(source), file(local / L"preview.ini") {
    opt.load(file);
    setWindowTitle("谱面预览 · " + q(song.title));
    setObjectName("preview");
    setWindowFlag(Qt::WindowMaximizeButtonHint, true);
    auto available = screen()->availableGeometry().size();
    setMinimumSize(880, 560);
    resize(std::min(1260, available.width() - 54),
           std::min(782, available.height() - 78));
    auto body = column(this, 16, 12);
    auto top = row(nullptr, 0, 8);
    auto texts = column(nullptr, 0, 2);
    auto name = label(q(song.title), "value");
    name->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    name->setToolTip(q(song.title));
    texts->addWidget(name);
    auto by = label(q(song.artist) + "   ·   ID " + QString::number(song.id),
                    "muted");
    by->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    texts->addWidget(by);
    top->addLayout(texts, 1);
    for (int i = 0; i < 6; ++i)
      if (!song.levels[i].empty()) {
        auto b = button(
            QString(difficulties[i]) +
                (i == 5 ? QString() : " " + q(song.levels[i])),
            [this, i] { selectChart(i); }, 0, "difficulty");
        b->setCheckable(true);
        b->setAccessibleName(difficulties[i]);
        levels[i] = b;
        top->addWidget(b);
      }
    applyTheme();
    body->addLayout(top);
    view = new ScoreView(chart, opt);
    auto settings = box();
    auto actions = row(settings, 9, 8);
    actions->addWidget(label("显示判定区间", "bold"));
    auto show = new Toggle("显示判定区间", opt.show, [this](bool on) {
      opt.show = on;
      modified = true;
      updateLegend();
    });
    show->setObjectName("showWindows");
    show->setToolTip("前后两键占用相同轨道时，判定区间以两键的时间中点为界。\n"
                     "红、绿色带整键缩短，金色只缩短重叠部分。");
    actions->addWidget(show);
    actions->addStretch();
    for (int i = 0; i < 3; ++i) {
      auto b = button(
          "",
          [this, i] {
            opt.enabled[i] = !opt.enabled[i];
            modified = true;
            updateLegend();
          },
          0, "grade");
      b->setCheckable(true);
      b->setAccessibleName(grades[i]);
      b->setToolTip(
          "点击显示或隐藏此档。标注时间为基础上限，纵连会缩短实际区间。");
      legend[i] = b;
      actions->addWidget(b);
    }
    actions->addStretch();
    actions->addWidget(button(
        "调整区间",
        [this] {
          stop();
          editRanges();
        },
        0xe713));
    body->addWidget(settings);
    updateLegend();
    auto info = row(nullptr, 0, 7);
    for (int n : {0, 12, 6, 3}) {
      auto b = button(
          n ? QString("%1 栏").arg(n) : "全曲", [this, n] { scale(n); }, 0,
          "zoom");
      b->setCheckable(true);
      b->setFixedHeight(29);
      b->setChecked(n == opt.columns);
      zooms[n] = b;
      info->addWidget(b);
    }
    info->addSpacing(15);
    info->addWidget(label("谱师", "muted"));
    creator = label({}, "chartCreator");
    creator->setAccessibleName("谱师");
    creator->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    creator->setMinimumWidth(96);
    creator->setTextInteractionFlags(Qt::TextSelectableByMouse);
    info->addWidget(creator, 1);
    stats = label({}, "muted");
    info->addWidget(stats);
    info->addSpacing(12);
    tempo = label({}, "currentBpm");
    tempo->setAccessibleName("当前 BPM");
    tempo->setToolTip("当前位置的 BPM，随播放和定位更新。");
    info->addWidget(tempo);
    tempoSpan = label({}, "muted");
    tempoSpan->setObjectName("tempoSpan");
    info->addWidget(tempoSpan);
    body->addLayout(info);
    body->addWidget(view, 1);
    view->seek = [this](double ms) {
      stop();
      setTime(ms, false);
    };
    view->zoom = [this] { scale(opt.columns ? 0 : 6); };
    auto legendText = row();
    legendText->addWidget(
        label("每栏从下往上读。点击定位，双击切换全曲与细节。",
              "muted"));
    legendText->addStretch();
    auto divisionHint = label("分栏显示分数，悬停查看分度", "muted");
    divisionHint->setVisible(opt.divisions);
    legendText->addWidget(divisionHint);
    legendText->addWidget(label("音符分度", "bold"));
    auto divisions = new Toggle(
        "音符分度", opt.divisions, [this, divisionHint](bool on) {
          opt.divisions = on;
          divisionHint->setVisible(on);
          modified = true;
          view->invalidate();
          QToolTip::hideText();
        });
    divisions->setObjectName("showDivisions");
    divisions->setToolTip("分数表示音符在当前小节中的位置，小节起点为 0。\n"
                          "例如 4/4 拍的第 2 拍为 1/4，第 4 拍为 3/4。\n"
                          "同押共用一个标记。全曲或密集处可悬停查看分度。");
    legendText->addWidget(divisions);
    body->addLayout(legendText);
    timeline = new Overview(chart);
    body->addWidget(timeline);
    auto controls = row(nullptr, 0, 8);
    play = button("播放", [this] { togglePlay(); }, 0xe768, "primary");
    play->setFixedWidth(86);
    play->setToolTip("按谱面时间移动指示线，不播放音频。空格键可暂停或继续。");
    controls->addWidget(play);
    controls->addWidget(button("上一键", [this] { step(-1); }, 0xe892));
    controls->addWidget(button("下一键", [this] { step(1); }, 0xe893));
    controls->addWidget(button("回到首键", [this] {
      stop();
      setTime(chart.firstMs);
    }));
    timeLabel = label({}, "clock");
    timeLabel->setMinimumWidth(184);
    timeLabel->setAlignment(Qt::AlignCenter);
    controls->addWidget(timeLabel, 1);
    auto rate = new FilterBox;
    rate->setAccessibleName("预览速度");
    rate->setToolTip("调整预览线的移动速度，不改变谱面 BPM 和判定区间。");
    rate->setObjectName("rate");
    for (double mul : {.25, .5, .75, 1., 1.25, 1.5, 2.})
      rate->addItem(QString::number(mul) + " ×", mul);
    rate->setFixedSize(96, 34);
    rate->setCurrentIndex(3);
    controls->addWidget(rate);
    controls->addWidget(button("关闭", [this] { accept(); }));
    body->addLayout(controls);
    connect(rate, &QComboBox::currentIndexChanged, this, [this, rate](int) {
      speed = rate->currentData().toDouble();
      base = current;
      clock.start();
    });
    connect(timeline, &QSlider::sliderPressed, this, [this] {
      wasPlaying = timer.isActive();
      stop();
    });
    connect(timeline, &QSlider::sliderReleased, this, [this] {
      if (wasPlaying) togglePlay();
    });
    connect(timeline, &QSlider::valueChanged, this, [this](int n) {
      setTime(n);
      base = current;
      clock.start();
    });
    timer.setTimerType(Qt::PreciseTimer);
    timer.setInterval(16);
    connect(&timer, &QTimer::timeout, this, [this] {
      setTime(base + clock.elapsed() * speed);
      if (current >= chart.lastMs + 1000) stop();
    });
    for (auto b : findChildren<QPushButton*>()) {
      b->setAutoDefault(false);
      b->setFocusPolicy(Qt::ClickFocus);
    }
    new QShortcut(QKeySequence(Qt::Key_Space), this, [this] { togglePlay(); });
    new QShortcut(QKeySequence(Qt::Key_Left), this, [this] { step(-1); });
    new QShortcut(QKeySequence(Qt::Key_Right), this, [this] { step(1); });
    if (levels.empty()) fail(L"此曲目没有已启用的难度。");
    selectChart(levels.count(preferred) ? preferred
                : levels.count(3)       ? 3
                                        : levels.rbegin()->first);
  }
  void persist() const {
    if (modified) opt.save(file);
  }
};
}  // namespace
void previewChart(QWidget* parent, const Song& song, int difficulty,
                  const Path& local) {
  Preview preview(parent, song, difficulty, local);
  if (parent && parent->testAttribute(Qt::WA_DontShowOnScreen))
    preview.setAttribute(Qt::WA_DontShowOnScreen);
  preview.exec();
  preview.persist();
}
}  // namespace chu
