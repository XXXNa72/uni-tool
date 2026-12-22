#include "support.h"
#include "app/startup/startup.h"
#include "ui/widgets.h"
#include <QDir>
#include <QEventLoop>
#include <QKeyEvent>
#include <QPainter>
#include <QTemporaryDir>
#include <cmath>
#include <iostream>

namespace chu::tests {
static void gameFolderTests() {
  QTemporaryDir scratch(QDir::currentPath() + "/build/game-folder-XXXXXX");
  check(scratch.isValid(), "isolated game folder settings");
  Window w(scratch.path().toStdWString());
  w.setAttribute(Qt::WA_DontShowOnScreen);
  w.root = w.local / L"game";
  auto scan = [&] {
    w.refresh();
    w.loading.wait();
    w.finish();
    w.show();
    settle();
  };
  auto buttonCount = [&](const QString& text) {
    int count = 0;
    for (auto* b : w.findChildren<QPushButton*>())
      if (b->isVisible() && b->isEnabled() && b->text() == text) ++count;
    return count;
  };
  auto pageText = [&] {
    QString text;
    auto* page = w.findChild<QScrollArea*>()->widget();
    for (auto* l : page->findChildren<QLabel*>()) text += l->text();
    return text;
  };
  scan();
  const auto missing = pageText();
  check(!w.data && missing.contains("没找到游戏文件夹") &&
            missing.contains("选择目录") && !missing.contains("segatools.ini") &&
            buttonCount("选择目录") == 1 && buttonCount("刷新") == 1,
        "missing game folder offers a single folder picker");

  const auto bin = w.root / L"bin";
  fs::create_directories(bin);
  for (const auto& folder : {w.root, bin}) {
    try {
      Game candidate(folder);
      fail(L"accepted an empty game folder");
    } catch (const GameNotFound& e) {
      check(QString::fromUtf8(e.what()).contains("请选择游戏所在的文件夹"),
            "invalid folder picker guidance");
    }
  }
  saveText(bin / iniName, "");
  scan();
  const auto invalid = pageText();
  check(!w.data && !w.error.isEmpty() && !invalid.contains(w.error) &&
            !invalid.contains("没找到游戏文件夹") &&
            buttonCount("查看详情") == 1,
        "unreadable settings keep diagnostics separate from the guidance");
}

void startupTests() {
  int swings = 0;
  double previous = 0;
  for (int ms = 0; ms <= greeting::durationMs + 1000; ++ms) {
    const auto current = greeting::wave(ms);
    if (previous < .99 && current >= .99) ++swings;
    previous = current;
  }
  check(swings == 2 && previous == 1.,
        "two outward waves, holding the last pose");
  check(greeting::durationMs == 1950 &&
            greeting::waveEndMs + greeting::wristLagMs < greeting::durationMs,
        "second wrist peak must arrive before the unchanged splash deadline");
  for (double t : {0., 172.5, 345., 517.5, 690., 862.5, 1035.}) {
    const double reference = .5 - .5 * std::cos(6.283185307179586 * t / 690.);
    check(std::abs(greeting::wave(greeting::waveStartMs + t / .64) -
                   reference) < 1e-8,
          "wave must run at 0.8 times the previous speed");
  }
  check(greeting::wave(greeting::waveEndMs - 1.) > .9999 &&
            greeting::wave(greeting::durationMs - greeting::wristLagMs) == 1.,
        "wrist must settle without snapping back at the end");
  QDir().mkpath("build/views");
  gameFolderTests();
  QTemporaryDir scratch(QDir::currentPath() + "/build/appearance-XXXXXX");
  check(scratch.isValid(), "isolated startup test settings");
  Window w(scratch.path().toStdWString());
  w.setAttribute(Qt::WA_DontShowOnScreen);
  greeting::UniRig uni;
  check(uni.ready(), "Uni illustration resource");
  auto mode = w.findChild<QComboBox*>("themeMode");
  check(mode && mode->count() == 3 && mode->currentIndex() == 0,
        "follow system by default");
  for (int index : {1, 2}) {
    mode->setCurrentIndex(index);
    const bool night = index == 2;
    const auto palette = QApplication::palette();
    const auto highlight = palette.color(QPalette::Highlight);
    check((palette.color(QPalette::Window).lightness() < 128) == night &&
              w.property("darkTheme").toBool() == night,
          "night mode palette");
    check(highlight.blue() > highlight.red() &&
              highlight.blue() > highlight.green(),
          "the active accent must be blue");
    Window restored(scratch.path().toStdWString());
    auto choice = restored.findChild<QComboBox*>("themeMode");
    check(choice && choice->currentIndex() == index &&
              restored.property("darkTheme").toBool() == night,
          "restore saved appearance");
  }
  mode->setCurrentIndex(0);
  QImage lastFrame;
  for (int ms : {0, 75, 614, 970, 1153, 1692, 1900}) {
    QImage frame(greeting::width, greeting::height,
                 QImage::Format_ARGB32_Premultiplied);
    frame.fill(Qt::transparent);
    QPainter painter(&frame);
    greeting::paintFrame(painter, uni, ms);
    painter.end();
    check(frame != lastFrame && frame.pixelColor(367, 169).alpha() == 255 &&
              frame.pixelColor(152, 64).blue() > 180 &&
              frame.pixelColor(152, 64).green() > 140 &&
              frame.pixelColor(0, 0).alpha() == 0,
          "greeting frame");
    check(frame.save(QString("build/views/uni-%1.png").arg(ms)),
          "greeting keyframes");
    lastFrame = frame;
  }
  const QIcon icon = w.windowIcon();
  const auto sizes = icon.availableSizes();
  QImage samples(368, 136, QImage::Format_ARGB32_Premultiplied);
  samples.fill(Qt::white);
  QPainter p(&samples);
  p.fillRect(0, 68, 368, 68, QColor("#252439"));
  int x = 12;
  for (int s : {16, 20, 24, 32, 40, 48, 64, 96, 128, 256}) {
    check(sizes.contains(QSize(s, s)), "missing native icon size");
    auto frame = icon.pixmap(QSize(s, s), 1.0);
    const auto img = frame.toImage();
    check(img.size() == QSize(s, s) && img.pixelColor(0, 0).alpha() == 0 &&
              img.pixelColor(s / 2, s / 2).alpha() > 240,
          "icon alpha or dimensions");
    if (s <= 64) {
      for (int y : {34, 102}) p.drawPixmap(x, y - s / 2, frame);
      x += s + 16;
    }
  }
  p.end();
  check(samples.save("build/views/toolbar-icons.png"), "DPI icon samples");
  const auto waitFor = [](int ms) {
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
  };
  StartupSplash splash(w);
  check(w.windowTitle() == "uni-tool" &&
            splash.windowTitle() == w.windowTitle() &&
            splash.accessibleName().startsWith("uni-tool "),
        "consistent application name");
  splash.setAttribute(Qt::WA_DontShowOnScreen);
  std::promise<std::unique_ptr<Data>> scan;
  w.loading = scan.get_future();
  splash.start();
  if (splash.isVisible()) {
    const auto first = splash.grab().toImage();
    waitFor(475);
    const auto second = splash.grab().toImage();
    check(first != second && !w.isVisible(),
          "startup must animate during the scan");
    check(second.save("build/views/startup.png"), "startup screenshot");
    QKeyEvent skip(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(&splash, &skip);
    check(!splash.isVisible() && w.isVisible() && w.loading.valid(),
          "skip while scan pending");
    w.hide();
    w.loading = {};
    splash.start();
    waitFor(greeting::durationMs + 300);
    check(!splash.isVisible() && w.isVisible(), "automatic startup transition");
  } else {
    check(w.isVisible(), "respect disabled system animations");
  }
  std::cout << "Icon and startup OK\n";
}
}  // namespace chu::tests
