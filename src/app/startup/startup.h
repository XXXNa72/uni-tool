#ifndef UNI_TOOL_SRC_APP_STARTUP_STARTUP_H_
#define UNI_TOOL_SRC_APP_STARTUP_STARTUP_H_

#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>
#include "app/startup/uni_rig.h"

namespace chu {
class Window;
namespace greeting {
// Two outward waves with a single return. Hold the second peak through the cut.
inline constexpr double waveSpeed = 0.8 * 0.8;
inline constexpr int waveStartMs = 75;
inline constexpr double wavePeriodMs = 690.0 / waveSpeed;
inline constexpr double waveEndMs = waveStartMs + 1.5 * wavePeriodMs;
inline constexpr double wristLagMs = 42.0 / waveSpeed;
inline constexpr int durationMs = 1950;
static_assert(waveEndMs + wristLagMs < durationMs && durationMs < 2000);
double wave(double ms);
inline constexpr int width = 736, height = 398;
void paintFrame(QPainter& p, UniRig& uni, int ms);
}  // namespace greeting

class StartupSplash final : public QWidget {
 public:
  explicit StartupSplash(Window& mainWindow);
  void start();

 protected:
  void paintEvent(QPaintEvent*) override;
  void closeEvent(QCloseEvent*) override;
  void keyPressEvent(QKeyEvent*) override;
  void mousePressEvent(QMouseEvent*) override;

 private:
  Window& mainWindow;
  QTimer timer;
  QElapsedTimer elapsed;
  greeting::UniRig uni;
  bool motion = true;
};
}  // namespace chu

#endif  // UNI_TOOL_SRC_APP_STARTUP_STARTUP_H_
