#include "support.h"
#include "features/charts/chart.h"
#include "ui/widgets.h"
#include <QAbstractScrollArea>
#include <QDialog>
#include <QDir>
#include <QMouseEvent>
#include <QSlider>
#include <QScrollBar>
#include <QTemporaryDir>
#include <cmath>

namespace chu::tests {
// The first synthetic TAP is isolated. Compare both bands to the painted key
// itself instead of duplicating the renderer's column layout or assuming 100%
// scaling.
static bool checkBandPixels(const QImage& plain, const QImage& tinted) {
  if (plain.isNull() || plain.size() != tinted.size()) return false;
  int left = plain.width(), right = -1, above = plain.height(), below = -1;
  const int bottom = int(plain.height() * .68);
  for (int y = bottom; y < plain.height(); ++y)
    for (int x = 0; x < plain.width() / 3; ++x) {
      auto c = plain.pixelColor(x, y);
      if (c.red() > 225 && c.green() < 120 && c.blue() > 75 && c.blue() < 140) {
        left = std::min(left, x);
        right = std::max(right, x);
        above = std::min(above, y);
        below = std::max(below, y);
      }
    }
  if (right - left < 24 || above > below) return false;
  int l = plain.width(), r = -1, t = plain.height(), b = -1;
  for (int y = bottom; y < plain.height(); ++y)
    for (int x = 0; x < plain.width() / 3; ++x) {
      if (plain.pixel(x, y) == tinted.pixel(x, y)) continue;
      l = std::min(l, x);
      r = std::max(r, x);
      t = std::min(t, y);
      b = std::max(b, y);
    }
  int tol = qCeil(2 * plain.devicePixelRatio());
  if (std::abs(l - left) > tol || std::abs(r - right) > tol || t >= above ||
      b <= below || std::abs((t + b) - (above + below)) > tol)
    return false;
  // Verify the outer green and middle red strips on both sides.
  for (int side : {-1, 1}) {
    const double mid = (above + below) / 2.;
    auto sample = [&](double f) {
      return tinted.pixelColor((left + right) / 2,
                               qRound(mid + side * f * (b - t) / 2.));
    };
    auto outer = sample(.83), middle = sample(.50), gold = sample(.27);
    if (outer.green() <= outer.red() || middle.red() <= middle.green() ||
        gold.red() <= gold.blue() || gold.green() <= gold.blue())
      return false;
  }
  return true;
}
// Check the isolated AIR, downward AIR, and the green spine and pink action
// of the hold in the middle column, independently of the display pixel ratio.
static bool checkAirPixels(const QImage& image) {
  int mint = 0, pink = 0, spine = 0;
  for (int y = 0; y < image.height(); ++y) {
    for (int x = image.width() / 3; x < image.width() * 2 / 3; ++x) {
      const QColor c = image.pixelColor(x, y);
      if (c.red() > 115 && c.red() < 202 && c.green() > 228 && c.blue() > 150 &&
          c.blue() < 220)
        ++mint;
      if (c.red() > 238 && c.green() > 112 && c.green() < 174 &&
          c.blue() > 163 && c.blue() < 220)
        ++pink;
      if (c.green() > 65 && c.green() > c.blue() + 12 && c.red() < 45) ++spine;
    }
  }
  return mint > 40 && pink > 40 && spine > 80;
}
// Click an actual digit on the isolated 500 ms row, at the display's scale.
static bool clickFirstDivision(QWidget* canvas, const QImage& shown,
                               const QImage& hidden, QSlider* slider) {
  for (int y = shown.height() * 2 / 3; y < shown.height(); ++y) {
    for (int x = 0; x < shown.width() / 3; ++x) {
      if (shown.pixel(x, y) == hidden.pixel(x, y) ||
          shown.pixelColor(x, y).red() < 190)
        continue;
      const auto pos = QPointF(x, y) / shown.devicePixelRatio();
      const auto global = canvas->mapToGlobal(pos);
      QMouseEvent down(QEvent::MouseButtonPress, pos, global, Qt::LeftButton,
                       Qt::LeftButton, Qt::NoModifier);
      QMouseEvent up(QEvent::MouseButtonRelease, pos, global, Qt::LeftButton,
                     Qt::NoButton, Qt::NoModifier);
      QApplication::sendEvent(canvas, &down);
      QApplication::sendEvent(canvas, &up);
      return slider->value() == 500;
    }
  }
  return false;
}
void verifyPreview(QWidget* parent, const Song& sample, int difficulty,
                   int position, QString prefix) {
  QTemporaryDir scratch(QDir::currentPath() + "/build/preview-XXXXXX");
  check(scratch.isValid(), "isolated preview test settings");
  Path work(scratch.path().toStdWString());
  bool toggled = false, seeked = false, zoomed = false;
  bool divisions = false, divisionSeek = false;
  const bool synthetic = sample.id < 0;
  bool metadata = false, bands = false, switched = false, timing = false,
       air = false;
  QTimer readback;
  readback.setSingleShot(true);
  QObject::connect(&readback, &QTimer::timeout, parent, [&] {
    for (auto* item : QApplication::topLevelWidgets()) {
      auto* dlg = qobject_cast<QDialog*>(item);
      if (!dlg || dlg->objectName() != "preview") continue;
      auto* option = dlg->findChild<QAbstractButton*>("showWindows");
      auto* grid = dlg->findChild<QAbstractButton*>("showDivisions");
      auto* area = dlg->findChild<QAbstractScrollArea*>("chartView");
      auto* slider = dlg->findChild<QSlider*>("timeline");
      if (area && slider && option) {
        auto* canvas = area->viewport();
        auto* credit = dlg->findChild<QLabel*>("chartCreator");
        auto* bpm = dlg->findChild<QLabel*>("currentBpm");
        auto* span = dlg->findChild<QLabel*>("tempoSpan");
        if (synthetic && credit && bpm && span) {
          metadata = credit->text() == "Sample 作譜" &&
                     bpm->text() == "BPM  120" &&
                     span->text() == "全曲 120–240";
          auto pick = [&](QString level) {
            for (auto* btn : dlg->findChildren<QPushButton*>("difficulty"))
              if (btn->accessibleName() == level) {
                btn->click();
                break;
              }
          };
          pick("BASIC");
          switched = credit->text().isEmpty() && credit->toolTip().isEmpty();
          pick("EXPERT");
          switched = switched && credit->text() == "XML only";
          pick("MASTER");
          switched = switched && credit->text() == "Sample 作譜";
          settle();
        }
        slider->setValue(position);
        timing = bpm && bpm->text() == "BPM  240";
        seeked = (slider->value() == position);
        if (option->isChecked()) option->click();
        auto without = canvas->grab().toImage();
        dlg->grab().save(prefix + "-normal.png");
        option->click();
        auto with = canvas->grab().toImage();
        dlg->grab().save(prefix + "-window.png");
        option->click();
        toggled = without.size() == with.size() && without != with &&
                  canvas->grab().toImage() == without &&
                  slider->value() == position;
        if (!synthetic) {
          for (auto* b : dlg->findChildren<QPushButton*>("zoom")) {
            if (!b->text().startsWith("6 ") && !b->text().startsWith("12 "))
              continue;
            b->click();
            settle();
            dlg->grab().save(prefix + (b->text().startsWith("6 ") ? "-six.png"
                                                                    : "-twelve.png"));
          }
        }
        for (auto* b : dlg->findChildren<QPushButton*>("zoom")) {
          if (!b->text().startsWith("3 ")) continue;
          b->click();
          zoomed = area->horizontalScrollBar()->maximum() > 0 &&
                   slider->value() == position;
          settle();
          const auto enlarged = canvas->grab().toImage();
          if (synthetic) air = checkAirPixels(enlarged);
          if (grid && grid->isChecked()) {
            grid->click();
            const auto hidden = canvas->grab().toImage();
            grid->click();
            divisions = enlarged != hidden && canvas->grab().toImage() == enlarged &&
                        slider->value() == position && !option->isChecked();
            // The label gutter is outside the playable lanes. Its switch must
            // not resize or shift the underlying keys or timing bands.
            for (int i = 0; i < 3 && divisions; ++i) {
              const int w = enlarged.width() / 3;
              const QRect tracks(i * w + w / 4, 0, w / 2, enlarged.height());
              divisions = hidden.copy(tracks) == enlarged.copy(tracks);
            }
            if (synthetic && divisions) {
              divisionSeek = clickFirstDivision(canvas, enlarged, hidden, slider);
              slider->setValue(position);
            }
          }
          option->click();
          settle();
          if (synthetic)
            bands = checkBandPixels(enlarged, canvas->grab().toImage());
          dlg->grab().save(prefix + "-detail.png");
          if (grid) grid->click();
          break;
        }
      }
      dlg->accept();
      return;
    }
    if (auto* modal = qobject_cast<QDialog*>(QApplication::activeModalWidget()))
      modal->reject();
  });
  readback.start(100);
  previewChart(parent, sample, difficulty, work);

  if (synthetic) {
    check(divisionSeek, "clicking a subdivision label seeks to the exact note");
    check(air, "AIR markers, hold spine and action color");
    check(metadata, "chart designer and BPM range");
    check(switched, "stale designer or cross-difficulty fallback");
    check(timing, "current BPM did not follow seek");
    check(bands, "timing bands must match the key width, colors and center");
  }
  check(toggled, "timing overlay must be reversible");
  check(seeked, "preview seek");
  check(zoomed, "zoom should not change the time");
  check(divisions, "subdivision labels toggle without disturbing notes");
  auto saved = Ini{readText(work / L"preview.ini", 4096)};
  check(saved.get("view", "windows") == "1" &&
            saved.get("view", "columns") == "3" &&
            saved.get("view", "divisions") == "0",
        "persist preview choices");
}
}  // namespace chu::tests
