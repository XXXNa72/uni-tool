#include "features/capture/results.h"
#include "features/capture/game_window.h"
#include <QTemporaryFile>
#include <utility>

namespace chu::capture {
namespace {
bool nearColor(QRgb pixel, QRgb expected) {
  return std::abs(qRed(pixel) - qRed(expected)) <= 44 &&
         std::abs(qGreen(pixel) - qGreen(expected)) <= 44 &&
         std::abs(qBlue(pixel) - qBlue(expected)) <= 44;
}

bool judgements(const QImage& board) {
  if (board.size() != judgementArea.size()) return false;
  auto pixel = [&](int x, int y) {
    return board.pixel(QPoint(x, y) - judgementArea.topLeft());
  };
  // Sample the gutters, not the variable hit counts or their text.
  int rows = 0;
  for (int y : {672, 712, 752, 792}) {
    rows += nearColor(pixel(651, y), 0x7900de);
    rows += nearColor(pixel(785, y), 0x6405dc);
  }
  return rows >= 6 && nearColor(pixel(714, 829), 0xff443c) &&
         nearColor(pixel(842, 829), 0x0096ff);
}

bool nextReady(const QImage& button) {
  if (button.size() != nextArea.size()) return false;
  const auto c = button.pixel(button.rect().center());
  // The active button also flashes pale pink. A modal dialog dims it.
  return nearColor(c, 0xf54148) ||
         (qRed(c) >= 240 && std::abs(qGreen(c) - 195) <= 16 &&
          std::abs(qBlue(c) - 189) <= 20);
}

QImage scoreMask(const QImage& panel) {
  if (panel.size() != scoreArea.size()) return {};
  auto pixel = [&](int x, int y) {
    return panel.pixel(QPoint(x, y) - scoreArea.topLeft());
  };
  if (!nearColor(pixel(495, 300), 0xffa21b) ||
      !nearColor(pixel(1087, 300), 0xffa21b))
    return {};

  // The lettering can shimmer. Track only its silhouette, ignoring the
  // high-score ribbon and the animated background. Zero is a valid score.
  auto ink = [&](int x, int y) {
    QRgb c = pixel(x, y);
    return std::min({qRed(c), qGreen(c), qBlue(c)}) < 175;
  };
  int rank = 0;
  for (int y = 366; y < 535; y += 6)
    for (int x = 970; x < 1350; x += 6) rank += ink(x, y);
  if (rank < 30) return {};
  QImage mask(144, 28, QImage::Format_Grayscale8);
  int lastDigit = 0;
  for (int y = 0; y < mask.height(); ++y) {
    auto line = mask.scanLine(y);
    for (int x = 0; x < mask.width(); ++x) {
      line[x] = ink(336 + 4 * x, 366 + 4 * y);
      if (x >= 126) lastDigit += line[x];
    }
  }
  return lastDigit >= 30 ? mask : QImage{};
}

bool sameScore(const QImage& a, const QImage& b) {
  if (a.isNull() || a.size() != b.size()) return false;
  int different = 0;
  for (int y = 0; y < a.height(); ++y) {
    const auto* left = a.constScanLine(y);
    const auto* right = b.constScanLine(y);
    for (int x = 0; x < a.width(); ++x)
      if (left[x] != right[x] && ++different > 40) return false;
  }
  return true;
}
}  // namespace

QImage ResultDetector::sample(qint64 now,
                              const std::function<QImage(QRect)>& read) {
  if (now - previous > 600 || now < previous) stableSince = awaySince = -1;
  previous = now;
  const auto board = read(judgementArea);
  if (!judgements(board)) {
    stableSince = -1;
    // Alt-Tab, a covered window, or toggling the results detail view must
    // not cause a second screenshot of the same play.
    if (board.isNull() || !captured) {
      awaySince = -1;
    } else if (awaySince < 0) {
      awaySince = now;
    } else if (now - awaySince >= 2000) {
      const auto button = read(nextArea);
      if (!button.isNull() && !nextReady(button)) captured = false;
      awaySince = -1;
    }
    return {};
  }
  awaySince = -1;
  if (captured) return {};
  if (!nextReady(read(nextArea))) {
    stableSince = -1;
    return {};
  }
  auto current = scoreMask(read(scoreArea));
  if (current.isNull()) {
    stableSince = -1;
    return {};
  }
  if (stableSince < 0 || !sameScore(digits, current)) {
    digits = std::move(current);
    stableSince = now;
    return {};
  }
  if (now - stableSince < 600) return {};
  stableSince = -1;
  auto frame = read({});
  if (!supportedClient(frame.size())) return {};
  auto crop = [&](QRect area) {
    return frame.copy(physicalRect(area, frame.size()))
        .scaled(area.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
  };
  // The page can change between the last probe and the full-frame read.
  if (!judgements(crop(judgementArea)) || !nextReady(crop(nextArea)) ||
      !sameScore(digits, scoreMask(crop(scoreArea))))
    return {};
  captured = true;
  return frame;
}

void ensureScreenshotDirectory(const Path& directory) {
  std::error_code ec;
  if (directory.empty() || link(directory.parent_path()) || link(directory) ||
      (!fs::create_directories(directory, ec) && ec) ||
      !fs::is_directory(directory, ec) || link(directory))
    fail(L"无法打开截图目录，请检查文件夹是否可用。");
}

Path saveResult(const Path& directory, const QImage& frame,
                const QDateTime& when) {
  ensureScreenshotDirectory(directory);
  QTemporaryFile file(QString::fromStdWString(
      (directory / L".uni-result-XXXXXX.tmp").wstring()));
  if (!file.open() || frame.isNull() || !frame.save(&file, "PNG") ||
      !file.flush())
    fail(L"未能保存结算截图，请检查剩余空间和文件夹权限。");
  file.close();
  const auto base = when.toString("yyyy-MM-dd_HH-mm-ss-zzz").toStdWString();
  for (int n = 0; n < 100; ++n) {
    const auto name = base + (n ? L"-" + to_wstring(n) : L"") + L".png";
    const auto target = directory / name;
    if (file.rename(QString::fromStdWString(target.wstring()))) {
      file.setAutoRemove(false);
      return target;
    }
    if (!fs::exists(target)) break;
  }
  fail(L"未能保存结算截图，请检查截图目录。");
}

ResultCapture::ResultCapture(std::function<void(Path)> onSaved,
                             std::function<void(QImage&)> overlay)
    : notify(std::move(onSaved)), paintOverlay(std::move(overlay)) {
  QObject::connect(&timer, &QTimer::timeout, &timer, [this] {
    try {
      tick();
    } catch (const std::exception&) {
      notify({});
    }
  });
}

void ResultCapture::start(const Game& game) {
  resume(game, true);
}

void ResultCapture::stop() {
  timer.stop();
  state = State::Off;
  deferred.reset();
}

void ResultCapture::pause() {
  timer.stop();
  state = State::Paused;
}

void ResultCapture::resume(const Game& game, bool active) {
  if (directory != game.screens) {
    detector = {};
    deferred.reset();
  }
  expected = game.bin / appName;
  directory = game.screens;
  state = active ? State::Active : State::Off;
  if (enabled() && !writing())
    timer.start(200);
  else
    timer.stop();
  if (auto saved = std::exchange(deferred, std::nullopt))
    notify(std::move(*saved));
}

void ResultCapture::finishSave(const Path& target) {
  Path saved;
  try {
    saved = saving.get();
  } catch (const std::exception&) {
    // Report the error in the tool without stealing focus from the game.
  }
  if (enabled()) timer.start(200);
  // A failed save has no filename, so check its original folder as well.
  if (target != directory) return;
  if (state == State::Paused)
    deferred = std::move(saved);
  else
    notify(std::move(saved));
}

void ResultCapture::tick() {
  const auto window = GetForegroundWindow();
  sample(qint64(GetTickCount64()), [&](QRect area) {
    return readGame(window, expected, area);
  });
}

void ResultCapture::sample(qint64 now, const std::function<QImage(QRect)>& read) {
  if (!enabled() || writing()) return;
  auto frame = detector.sample(now, read);
  if (frame.isNull()) return;
  // Use the current UI settings here. Only the finished pixels go to the
  // writer, which can outlive a change of game directory or overlay.
  if (paintOverlay) paintOverlay(frame);
  // Stopping capture must never interrupt a PNG write already in progress.
  saving.start(
      [target = directory, frame = std::move(frame),
       when = QDateTime::currentDateTime()](std::stop_token) {
        return saveResult(target, frame, when);
      },
      [this, target = directory] { finishSave(target); });
  timer.stop();
}
}  // namespace chu::capture
