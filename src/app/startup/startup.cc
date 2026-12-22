#include "app/startup/startup.h"
#include "app/startup/artwork.h"
#include "ui/ui.h"
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <cmath>

namespace chu {
namespace {
void glint(QPainter& p, QPointF pos, double radius, double angle, QColor ink) {
  QPainterPath shape;
  shape.moveTo(0, -1);
  shape.cubicTo(.13, -.26, .23, -.15, .9, 0);
  shape.cubicTo(.23, .15, .13, .26, 0, 1);
  shape.cubicTo(-.13, .26, -.23, .15, -.9, 0);
  shape.cubicTo(-.23, -.15, -.13, -.26, 0, -1);
  p.save();
  p.translate(pos);
  p.rotate(angle);
  p.scale(radius, radius);
  p.fillPath(shape, ink);
  p.restore();
}
// The artwork is embedded in the executable. Keep its original aspect ratio,
// framing the scene just above the arcade credit counter at the bottom.
const QRectF scene(8, 7, 720, 381);
const QImage& loginBackdrop(const QPainter& painter) {
  static const QImage source = greeting::embeddedPng(104);
  // Cache the high-quality downsample once at the actual display scale.
  static QImage background;
  const auto target = painter.deviceTransform().mapRect(scene).size().toSize();
  if (target != background.size())
    background =
        source.scaled(target, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
  return background;
}

void startupStatus(QPainter& p, double progress) {
  // Use the deep violet of the original login title against light glass.
  const double x = scene.center().x();
  const double y = scene.bottom() - 32;
  p.save();
  p.translate(x, y);
  QPainterPath plate;
  plate.moveTo(-132, -19);
  plate.lineTo(145, -19);
  plate.lineTo(129, 19);
  plate.lineTo(-148, 19);
  plate.closeSubpath();
  p.fillPath(plate.translated(0., 2.), QColor(61, 58, 144, 68));
  QLinearGradient white(0, -19, 0, 19);
  white.setColorAt(0, QColor(255, 255, 255, 252));
  white.setColorAt(1, QColor(240, 252, 255, 237));
  p.setPen(QPen(Qt::white, 1.6));
  p.setBrush(white);
  p.drawPath(plate);
  p.setPen(QPen(QColor(105, 111, 161, 100), 1.));
  p.drawLine(QPointF(-14, -10), QPointF(-20, 8));
  QFont wordmark("Segoe UI");
  wordmark.setWeight(QFont::Bold);
  wordmark.setPixelSize(19);
  p.setFont(wordmark);
  p.setPen(QColor("#514a89"));
  p.drawText(QRectF(-119, -18, 96, 32), Qt::AlignCenter, productName);
  QFont status("Microsoft YaHei UI");
  status.setWeight(QFont::Bold);
  status.setPixelSize(17);
  status.setLetterSpacing(QFont::AbsoluteSpacing, 2.);
  p.setFont(status);
  p.drawText(QRectF(-8, -17, 126, 32), Qt::AlignCenter, "正在启动");
  p.setClipPath(plate, Qt::IntersectClip);
  QLinearGradient ribbon(-148, 0, 132, 0);
  ribbon.setColorAt(0, QColor("#00e8b2"));
  ribbon.setColorAt(.32, QColor("#00d1f4"));
  ribbon.setColorAt(.55, QColor("#4567ff"));
  ribbon.setColorAt(.79, QColor("#d54ceb"));
  ribbon.setColorAt(1, QColor("#ffc44e"));
  p.fillRect(QRectF(-148, 15, 280, 4), QColor("#cfd9eb"));
  p.fillRect(QRectF(-148, 15, progress * 280, 4), ribbon);
  p.restore();
}
}  // namespace

void greeting::paintFrame(QPainter& p, UniRig& uni, int ms) {
  const int elapsed = std::clamp(ms, 0, durationMs);
  const double t = elapsed / 1000.;
  p.save();
  p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
  p.setPen(Qt::NoPen);
  for (int i = 7; i > 0; --i) {
    p.setBrush(QColor(39, 40, 94, 15 - i));
    p.drawRoundedRect(scene.adjusted(-i, 2 - i, i, 2 + i), 12 + i, 12 + i);
  }
  QPainterPath clip;
  clip.addRoundedRect(scene, 12, 12);
  p.setClipPath(clip, Qt::IntersectClip);
  p.drawImage(scene, loginBackdrop(p));

  // Tiny highlights follow the four-point stars in the sky and skyline.
  const QPointF points[] = {{31, 27},  {142, 40}, {86, 54},
                            {449, 78}, {544, 87}, {613, 254}};
  for (int i = 0; i < 6; ++i) {
    double pulse = .5 + .5 * std::cos(t * 4.3 + i * 2.4);
    glint(p, points[i], 3. + 8. * pulse, i < 2 ? -24. : 8.,
          QColor(255, 255, 255, int(215 * pulse)));
  }
  // At normal desktop DPI render the moving artwork at 2x before reducing
  // it. This preserves thin moving outlines without resampling the backdrop.
  const QPointF origin(24., 72.);
  if (p.deviceTransform().m11() < 1.5) {
    const QRect layer(86, 48, 470, 340);
    QImage high(layer.size() * 2, QImage::Format_ARGB32_Premultiplied);
    high.fill(Qt::transparent);
    QPainter detail(&high);
    detail.setRenderHints(p.renderHints());
    detail.setPen(Qt::NoPen);
    detail.scale(2., 2.);
    uni.paint(detail, elapsed, origin - layer.topLeft(), .765);
    detail.end();
    const auto target = p.deviceTransform().mapRect(QRectF(layer)).size().toSize();
    p.drawImage(layer, high.scaled(target, Qt::IgnoreAspectRatio,
                                   Qt::SmoothTransformation));
  } else {
    uni.paint(p, elapsed, origin, .765);
  }
  startupStatus(p, elapsed / double(durationMs));
  p.restore();
}

StartupSplash::StartupSplash(Window& window)
    : QWidget(nullptr, Qt::SplashScreen | Qt::FramelessWindowHint),
      mainWindow(window) {
  setAttribute(Qt::WA_TranslucentBackground);
  setAttribute(Qt::WA_QuitOnClose, false);
  setWindowTitle(productName);
  setAccessibleName(QString("%1 正在启动，单击或按 Esc 跳过").arg(productName));
  setFixedSize(greeting::width, greeting::height);
  BOOL animate = TRUE;
  if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animate, 0))
    motion = animate;
  timer.setTimerType(Qt::PreciseTimer);
  connect(&timer, &QTimer::timeout, this, [this] {
    // Loading continues in Window, including when the user skips this screen.
    const auto ms = elapsed.elapsed();
    if (ms >= greeting::durationMs) {
      close();
      return;
    }
    update();
  });
}
void StartupSplash::start() {
  if (!motion || !uni.ready()) {
    mainWindow.show();
    return;
  }
  move(mainWindow.screen()->availableGeometry().center() - rect().center());
  elapsed.start();
  show();
  timer.start(16);
}
void StartupSplash::closeEvent(QCloseEvent* e) {
  timer.stop();
  mainWindow.show();
  e->accept();
}
void StartupSplash::mousePressEvent(QMouseEvent*) { close(); }
void StartupSplash::keyPressEvent(QKeyEvent* e) {
  if (e->key() == Qt::Key_Escape || e->key() == Qt::Key_Space ||
      e->key() == Qt::Key_Return)
    close();
  else
    QWidget::keyPressEvent(e);
}
void StartupSplash::paintEvent(QPaintEvent*) {
  QPainter p(this);
  greeting::paintFrame(p, uni, elapsed.isValid() ? int(elapsed.elapsed()) : 0);
}
}  // namespace chu
