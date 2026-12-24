#include "support.h"
#include "features/capture/game_window.h"
#include "features/capture/results.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDeadlineTimer>
#include <QDir>
#include <QEvent>
#include <QImageReader>
#include <QPainter>
#include <QTemporaryDir>
#include <thread>

namespace chu::tests {
namespace {
using namespace capture;

// No player data or game assets. Only the layout of the result panels matters.
QImage resultScreen() {
  QImage frame(1920, 1080, QImage::Format_RGB32);
  frame.fill(Qt::white);
  QPainter p(&frame);
  QLinearGradient purple(642, 0, 908, 0);
  purple.setColorAt(0, QColor("#7900de"));
  purple.setColorAt(.5, QColor("#6804dc"));
  purple.setColorAt(1, QColor("#4a0cd6"));
  for (int y : {656, 696, 736, 776}) p.fillRect(642, y, 267, 34, purple);
  p.fillRect(642, 814, 131, 26, QColor("#ff443c"));
  p.fillRect(777, 814, 132, 26, QColor("#0096ff"));
  for (int x : {330, 938}) p.fillRect(x, 278, 196, 40, QColor("#ffa21b"));
  for (int x : {352, 438, 524, 610, 696, 782, 860}) {
    p.fillRect(x, 377, 41, 81, QColor("#50475a"));
    p.fillRect(x + 12, 391, 17, 53, Qt::white);
  }
  p.fillRect(1090, 371, 126, 152, QColor("#50475a"));
  p.fillRect(1120, 400, 66, 94, Qt::white);
  p.fillRect(1280, 1025, 160, 55, QColor("#becec7"));
  p.fillRect(1440, 1025, 160, 55, QColor("#f54148"));
  p.end();
  return frame;
}

QImage without(QImage frame, QRect area) {
  QPainter p(&frame);
  p.fillRect(area, Qt::white);
  p.end();
  return frame;
}

struct Replay {
  ResultDetector detector;
  qint64 now = 1000;
  int fullReads = 0;
  QImage last;

  // A different full frame simulates a transition during the last read.
  int poll(const QImage& frame, int ticks, const QImage* full = nullptr) {
    auto read = [&](QRect area) {
      if (area.isNull()) {
        ++fullReads;
        return full ? *full : frame;
      }
      if (frame.isNull()) return QImage{};
      return frame.copy(physicalRect(area, frame.size()))
          .scaled(area.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    };
    int shots = 0;
    for (int i = 0; i < ticks; ++i) {
      auto image = detector.sample(now, read);
      now += 200;
      if (image.isNull()) continue;
      last = image;
      ++shots;
    }
    return shots;
  }
};

void checkResultFiles(const QImage& frame) {
  QTemporaryDir scratch(QDir::currentPath() + "/build/results-XXXXXX");
  check(scratch.isValid(), "isolated screenshot folder");
  const auto folder = Path(scratch.path().toStdWString()) / L"screenshots";
  const auto when = QDateTime::fromMSecsSinceEpoch(1700000000123LL);
  const auto first = saveResult(folder, frame, when);
  const auto other = without(frame, frame.rect());
  const auto second = saveResult(folder, other, when);
  check(first.parent_path() == folder && second.parent_path() == folder &&
            first != second && first.extension() == L".png",
        "same timestamp creates two distinct screenshots");
  const auto name = QString::fromStdWString(first.wstring());
  check(QImageReader::imageFormat(name) == "png" && QImage(name) == frame &&
            QImage(QString::fromStdWString(second.wstring())) == other,
        "native PNG pixels preserved without overwriting the first shot");
  rejects([&] { saveResult(first, frame, when); },
          "a regular file cannot be used as a screenshot folder");
}

void checkQueuedWrites(const QImage& frame) {
  QTemporaryDir scratch(QDir::currentPath() + "/build/result-writes-XXXXXX");
  check(scratch.isValid(), "isolated asynchronous screenshots");
  auto game = [&](const W& name) {
    auto root = Path(scratch.path().toStdWString()) / name;
    saveText(root / L"bin" / iniName, "[packinfo]\nversion=2.50.00\n");
    return Game(root);
  };
  const auto first = game(L"first"), second = game(L"second");
  std::vector<Path> saved;
  ResultCapture shots([&](Path path) { saved.push_back(std::move(path)); });
  qint64 now = 1000;
  auto play = [&] {
    for (int i = 0; i < 4; ++i, now += 200) {
      shots.sample(now, [&](QRect area) {
        return area.isNull() ? frame : frame.copy(area);
      });
    }
  };
  auto deliver = [&] {
    QDeadlineTimer deadline(5000);
    while (shots.writing() && !deadline.hasExpired()) {
      QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
      std::this_thread::yield();
    }
    check(!shots.writing(), "PNG completion needs no sampling timer");
  };

  shots.start(first);
  play();
  shots.stop();
  check(shots.writing() && saved.empty() && !shots.enabled(),
        "turning capture off leaves the write in progress");
  deliver();
  check(saved.size() == 1 && saved.back().parent_path() == first.screens &&
            fs::is_regular_file(saved.back()) && !shots.enabled(),
        "a pending shot survives stop without restarting detection");
  shots.start(first);
  play();
  check(!shots.writing(), "reenabling capture does not duplicate the score");

  shots.start(second);
  play();
  shots.pause();
  deliver();
  check(saved.size() == 1, "hold completed shot during catalog replacement");
  shots.resume(second, true);
  check(saved.size() == 2 && saved.back().parent_path() == second.screens,
        "a same-folder refresh receives the completed shot");

  shots.start(first);
  play();
  check(shots.writing(), "a new result starts a separate write");
  shots.pause();
  shots.resume(second, true);
  deliver();
  Catalog catalog;
  catalog.scanPhotos(first);
  check(saved.size() == 2 && shots.enabled() && catalog.photos.size() == 2,
        "a late completion is isolated from a different game folder");

  auto invalid = first;
  invalid.screens = first.bin / iniName;
  shots.start(invalid);
  play();
  deliver();
  check(saved.size() == 3 && saved.back().empty() && shots.enabled(),
        "a write failure reports once and releases the writer");
  shots.start(first);
  shots.start(invalid);
  play();
  shots.pause();
  shots.resume(first, true);
  deliver();
  check(saved.size() == 3, "a previous folder's failure cannot affect this game");
}
}  // namespace

void resultTests() {
  using namespace capture;
  check(supportedClient({960, 540}) && !supportedClient({1280, 960}) &&
            !supportedClient({640, 360}) && readGame(nullptr, {}).isNull(),
        "only supported game clients can be captured");
  const auto result = resultScreen();
  QImage game(result.size(), result.format());
  game.fill(Qt::black);
  Replay replay;
  check(replay.poll(game, 8) == 0 && replay.fullReads == 0,
        "no full frame capture outside results");
  for (QRect missing : {QRect(640, 650, 272, 162), QRect(640, 814, 134, 28),
                        QRect(777, 814, 134, 28), QRect(330, 278, 196, 40),
                        QRect(938, 278, 196, 40), QRect(335, 365, 576, 110),
                        QRect(970, 365, 380, 170), QRect(1440, 1025, 160, 55)})
    check(replay.poll(without(result, missing), 8) == 0,
          "incomplete, obscured or disabled result panel ignored");

  const auto scaledResult = result.scaled(1280, 720, Qt::IgnoreAspectRatio,
                                           Qt::SmoothTransformation);
  const auto zero = without(
      scaledResult, physicalRect({335, 365, 510, 110}, scaledResult.size()));
  check(replay.poll(zero, 3) == 0 && replay.poll(scaledResult, 3) == 0 &&
            replay.fullReads == 0,
        "score change restarts the settling delay");
  check(replay.poll(scaledResult, 16) == 1 && replay.last == scaledResult &&
            replay.fullReads == 1,
        "one native-resolution image after the score settles");
  check(replay.poll({}, 15) == 0 && replay.poll(scaledResult, 8) == 0,
        "unavailable foreground does not rearm capture");
  const auto details = without(result, judgementArea);
  check(replay.poll(details, 16) == 0 && replay.poll(result, 8) == 0 &&
            replay.poll(game, 4) == 0 && replay.poll(result, 8) == 0,
        "score details and brief transitions do not duplicate a shot");
  check(replay.poll(game, 14) == 0 && replay.poll(result, 8) == 1,
        "a new play can produce the exact same result");

  Replay race;
  QImage dimmed = result;
  QPainter(&dimmed).fillRect(nextArea, QColor("#c89e96"));
  check(race.poll(dimmed, 8) == 0, "modal dialog dims the next button");
  check(race.poll(result, 8, &game) == 0 && race.fullReads > 0,
        "reject a scene change between detection and the final capture");
  check(race.poll(scaledResult, 8, &zero) == 0,
        "reject a different score in the final frame");
  check(race.poll(zero, 8) == 1 && race.last == zero,
        "a rejected frame does not use up the shot and zero scores are valid");
  checkResultFiles(scaledResult);
  checkQueuedWrites(result);
}
}  // namespace chu::tests
