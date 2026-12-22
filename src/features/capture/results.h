#ifndef UNI_TOOL_SRC_FEATURES_CAPTURE_RESULTS_H_
#define UNI_TOOL_SRC_FEATURES_CAPTURE_RESULTS_H_

#include "core/core.h"
#include <QDateTime>
#include <QImage>
#include <QTimer>
#include <future>

namespace chu::capture {
// Reference coordinates in the 1920 x 1080 results layout.
inline const QRect judgementArea(640, 650, 272, 194);
inline const QRect scoreArea(320, 270, 1076, 288);
inline const QRect nextArea(1498, 1062, 23, 13);

class ResultDetector {
 public:
  // A null crop means the game is unavailable. Only request a native frame
  // (empty rectangle) once a complete result has settled.
  QImage sample(qint64 nowMs, const std::function<QImage(QRect)>& read);

 private:
  qint64 previous = -1, stableSince = -1, awaySince = -1;
  bool captured = false;
  QImage digits;
};

void ensureScreenshotDirectory(const Path& directory);
Path saveResult(const Path& directory, const QImage& frame,
                const QDateTime& when);

class ResultCapture {
 public:
  explicit ResultCapture(std::function<void(Path)> onSaved,
                         std::function<void(QImage&)> paintOverlay = {});
  void start(const Game& game);
  void stop();
  bool enabled() const { return timer.isActive(); }

 private:
  void tick();
  void finishSave();
  std::function<void(Path)> notify;
  std::function<void(QImage&)> paintOverlay;
  QTimer timer;
  Path expected, directory;
  ResultDetector detector;
  std::future<Path> saving;
};
}  // namespace chu::capture

#endif  // UNI_TOOL_SRC_FEATURES_CAPTURE_RESULTS_H_
