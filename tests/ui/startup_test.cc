#include "support.h"
#include "app/startup/startup.h"
#include "ui/async_task.h"
#include "ui/widgets.h"
#include <QDeadlineTimer>
#include <QDir>
#include <QEventLoop>
#include <QKeyEvent>
#include <QPainter>
#include <QTemporaryDir>
#include <QTimer>
#include <cmath>
#include <iostream>
#include <future>
#include <thread>

namespace chu::tests {
static void readTaskTests() {
  using ui::TaskState;
  using namespace std::chrono_literals;
  ui::AsyncTask<int> task;
  check(!task.valid() && task.state() == TaskState::Idle, "new task is idle");
  std::promise<void> entered, resume;
  auto enteredFuture = entered.get_future();
  std::promise<bool> stopped;
  auto oldStopped = stopped.get_future();
  int stale = 0;
  task.start(
      [ready = std::move(entered), gate = resume.get_future(),
       exit = std::move(stopped)](std::stop_token stop,
                                  ui::TaskProgress report) mutable {
        report(1, 3);
        ready.set_value();
        const auto status = gate.wait_for(5s);
        exit.set_value(status == std::future_status::ready && stop.stop_requested());
        return 1;
      },
      [&] { ++stale; }, [&](size_t, size_t) { ++stale; });
  check(enteredFuture.wait_for(5s) == std::future_status::ready &&
            task.state() == TaskState::Running,
        "a read can be in flight without the UI processing events");
  task.cancel();
  check(!task.valid() && task.state() == TaskState::Cancelled &&
            oldStopped.wait_for(0s) == std::future_status::timeout,
        "cancel releases the UI before outstanding I/O returns");
  QEventLoop loop;
  const auto uiThread = std::this_thread::get_id();
  int answer = 0;
  task.start([uiThread](std::stop_token) {
    return std::this_thread::get_id() == uiThread ? 0 : 42;
  }, [&] {
    if (std::this_thread::get_id() == uiThread) answer = task.get();
    loop.quit();
  });
  QTimer::singleShot(4000, &loop, &QEventLoop::quit);
  loop.exec();
  resume.set_value();
  check(answer == 42 && !task.valid() && task.state() == TaskState::Completed,
        "a replacement finishes on the UI thread before the old worker exits");
  check(oldStopped.wait_for(5s) == std::future_status::ready && oldStopped.get(),
        "the retired worker receives a stop request");
  task.start([](std::stop_token) -> int { throw std::runtime_error("scan"); },
             [&] { ++stale; });
  task.wait();
  rejects([&] { task.get(); }, "exceptions cross the worker boundary");
  QApplication::sendPostedEvents(&task, QEvent::MetaCall);
  check(!task.valid() && task.state() == TaskState::Failed && stale == 0,
        "stale results and progress cannot reach the next run");

  ui::AsyncTask<void> batch;
  int updates = 0;
  size_t last = 0;
  QEventLoop finished;
  batch.start([](std::stop_token, ui::TaskProgress progress) {
    for (size_t n = 1; n <= 1000; ++n) progress(n, 1000);
  }, [&] { finished.quit(); }, [&](size_t n, size_t) {
    ++updates;
    last = n;
  }, ui::Execution::Pool);
  batch.wait();  // No events have been dispatched yet.
  QTimer::singleShot(4000, &finished, &QEventLoop::quit);
  finished.exec();
  check(updates == 1 && last == 1000 && batch.state() == TaskState::Completed,
        "a burst of pending updates delivers only the latest progress");
  batch.get();

  std::promise<bool> cancelled;
  auto retired = cancelled.get_future();
  {
    ui::AsyncTask<void> closing;
    closing.start([ack = std::move(cancelled)](std::stop_token stop) mutable {
      std::promise<void> signal;
      auto ready = signal.get_future();
      std::stop_callback notify(stop, [&] { signal.set_value(); });
      ack.set_value(ready.wait_for(4s) == std::future_status::ready);
    }, [&] { ++stale; });
  }
  check(retired.wait_for(5s) == std::future_status::ready && retired.get(),
        "destroying a task requests cancellation even before the worker starts");
  QApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
  check(stale == 0, "no callback reaches a destroyed task");
}

static void gameFolderTests() {
  QTemporaryDir scratch(QDir::currentPath() + "/build/game-folder-XXXXXX");
  check(scratch.isValid(), "isolated game folder settings");
  Window w(scratch.path().toStdWString());
  w.setAttribute(Qt::WA_DontShowOnScreen);
  w.root = w.local / L"game";
  auto scan = [&] {
    w.refresh();
    check(w.loading.valid() && !w.data,
          "scan waits for the UI to take its result");
    // Dispatch only queued calls, never timer events. The worker may post
    // its notification slightly after making the future ready.
    QDeadlineTimer deadline(5000);
    while (w.loading.valid() && !deadline.hasExpired()) {
      QApplication::sendPostedEvents(&w.loading, QEvent::MetaCall);
      std::this_thread::yield();
    }
    check(!w.loading.valid(), "a queued call completes the scan without a timer");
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

  saveText(bin / iniName, "[packinfo]\nversion=2.50.00\n");
  std::stop_source cancelled;
  cancelled.request_stop();
  rejects([&] { Data attempt(w.root, cancelled.get_token()); },
          "cancelled startup cannot publish a partial catalog");
  scan();
  check(w.data != nullptr, "a new scan uses its own cancellation state");
  w.refresh();
  auto* page = w.findChild<QScrollArea*>()->widget();
  for (auto* b : page->findChildren<QPushButton*>())
    if (b->text() == "取消读取") b->click();
  check(w.loading.state() == ui::TaskState::Cancelled && !w.loading.valid() &&
            pageText().contains("已取消读取") && buttonCount("刷新") == 1,
        "cancelling a catalog scan restores the refresh action");
  scan();
  check(w.data && w.error.isEmpty(), "catalog scan can restart after cancellation");

  // Consume one result synchronously as the smoke test does. Its queued
  // notification must be harmless when the next scan starts.
  w.refresh();
  w.loading.wait();
  w.finish();
  check(w.data && w.error.isEmpty(), "synchronous scan still works");
  scan();
  check(w.data && w.error.isEmpty(), "a stale notification cannot spoil a scan");

  // Destroy the receiver before delivery, then drain any queued callbacks.
  {
    Window closing(w.local);
    closing.root = w.root;
    closing.refresh();
    closing.loading.wait();
  }
  QApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
}

static void greetingMotionTests() {
  using namespace greeting;
  check(durationMs == 1950 && waveEndMs + wristLagMs < durationMs,
        "second wrist peak must arrive before the unchanged splash deadline");
  check(wave(0) == 0. && wave(firstPeakMs) > wave(waveEndMs) &&
            wave(waveEndMs) - wave(returnMs) > .5 && wave(returnMs) >= 0.,
        "a full first wave and a lighter second wave after a clear return");
  for (int ms : {waveStartMs, firstPeakMs, returnMs, waveEndMs}) {
    check(std::abs(wave(ms) - wave(ms - 1)) < .0001 &&
              std::abs(wave(ms + 1) - wave(ms)) < .0001,
          "ease to rest on both sides of each turn");
  }

  int blinks = 0, blinkMs = 0, closedMs = 0;
  bool smoothWave = true, direction = true, smoothBlink = true;
  for (int ms = 1; ms <= durationMs; ++ms) {
    const double step = wave(ms) - wave(ms - 1);
    smoothWave &= std::abs(step) < .005;
    if (ms <= waveStartMs || ms > waveEndMs)
      direction &= step == 0.;
    else if (ms > firstPeakMs && ms <= returnMs)
      direction &= step <= 0.;
    else
      direction &= step >= 0.;

    const double lids = blink(ms);
    const double previous = blink(ms - 1);
    smoothBlink &= lids >= 0. && lids <= 1. && std::abs(lids - previous) < .04;
    if (lids > 0.) {
      smoothBlink &= ms > firstPeakMs && ms < returnMs;
      if (previous == 0.) ++blinks;
      ++blinkMs;
      if (lids >= .99) ++closedMs;
    }
  }
  check(smoothWave, "no sudden jumps in the wave");
  check(direction, "two outward strokes, one return and holds at both ends");
  check(smoothBlink, "eyelids close and reopen smoothly during the nod");
  check(blinks == 1 && blinkMs < 300 && closedMs >= 16 &&
            blink(0) == 0. && blink(durationMs) == 0.,
        "one brief visible blink with eyes open at both ends");
}

void startupTests() {
  readTaskTests();
  greetingMotionTests();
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
  for (int ms : {0, 75, 614, 785, 835, 915, 970, 1153, 1692, 1900}) {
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
  w.loading.start([](std::stop_token stop) {
    std::promise<void> finished;
    auto signal = finished.get_future();
    std::stop_callback notify(stop, [&] { finished.set_value(); });
    signal.wait();
    return std::unique_ptr<Data>{};
  }, [] {});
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
    w.loading.cancel();
    splash.start();
    waitFor(greeting::durationMs + 300);
    check(!splash.isVisible() && w.isVisible(), "automatic startup transition");
  } else {
    check(w.isVisible(), "respect disabled system animations");
  }
  std::cout << "Icon and startup OK\n";
}
}  // namespace chu::tests
