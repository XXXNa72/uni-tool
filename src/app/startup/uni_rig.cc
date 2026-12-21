#include "app/startup/uni_rig.h"
#include "app/startup/startup.h"
#include <QPainter>
#include <QPainterPath>
#include <QTransform>
#include <cmath>
#include <algorithm>
#include "app/startup/artwork.h"

namespace chu::greeting {
namespace {
double smooth(double a, double b, double x) {
  const double u = std::clamp((x - a) / (b - a), 0., 1.);
  return u * u * (3. - 2. * u);
}
struct Pose {
  double lift, swing, smile, drift, turn, wrist, shoulder, release;
  QTransform upper;
  explicit Pose(double ms) {
    // Start with the hand already raised, avoiding a rushed lift or drop.
    release = smooth(waveEndMs + wristLagMs, durationMs, ms);
    lift = .96 + .04 * smooth(0, waveStartMs, ms) - .06 * release;
    swing = wave(ms);
    // Delay and soften the reaction at each joint. Sampling the same wave
    // by time keeps the motion identical even when a frame is skipped.
    const double lag = wavePeriodMs * .075;
    const double follow = .70 * wave(ms - lag) + .30 * wave(ms - 1.6 * lag);
    shoulder = .65 * wave(ms - 1.75 * lag) + .35 * wave(ms - 2.5 * lag);
    shoulder *= 1. - .18 * release;
    upper.translate(362, 244)
        .rotate(5.1 * follow - 1.4 * release)
        .translate(-362, -244);
    smile = (.58 + .42 * smooth(0, 315, ms)) *
            (1. - .32 * smooth(1570, durationMs, ms));
    drift = std::sin(ms * .0036);
    turn = 1.2 - 5.2 * smooth(45, 540, ms) + 1.9 * wave(ms - 110. / waveSpeed) +
           .7 * shoulder + 4.2 * smooth(1430, durationMs, ms);
    wrist = wave(ms - wristLagMs);
  }
};
void piece(QPainter& p, const QImage& art, const QPainterPath& mask) {
  p.save();
  p.setClipPath(mask, Qt::IntersectClip);
  const auto area = mask.boundingRect();
  p.drawImage(area, art, area);
  p.restore();
}
void head(QPainter& p, const QImage& art, const Pose& pose) {
  p.save();
  p.translate(452, 183);
  p.rotate(pose.turn);
  p.translate(-452, -183);
  QPainterPath hair;
  hair.moveTo(343, -1);
  hair.lineTo(567, -1);
  hair.lineTo(576, 215);
  hair.lineTo(525, 212);
  hair.lineTo(509, 201);
  hair.cubicTo(503, 198, 501, 189, 476, 188);
  hair.lineTo(473, 180);
  hair.lineTo(454, 186);
  hair.lineTo(438, 181);
  hair.lineTo(432, 176);
  hair.lineTo(411, 209);
  hair.lineTo(384, 206);
  hair.lineTo(358, 191);
  hair.lineTo(345, 156);
  hair.closeSubpath();
  piece(p, art, hair);
  // Animate only the smile, keeping the illustrated eyes intact.
  p.save();
  p.translate(450, 160);
  p.scale(.84, .10 + .84 * pose.smile);
  QPainterPath mouth;
  mouth.moveTo(-8, -1.4);
  mouth.quadTo(0, 0, 8, -1.4);
  mouth.cubicTo(5, 8, -4, 9, -8, -1.4);
  QLinearGradient rose(0, -1, 0, 5);
  rose.setColorAt(0, QColor("#813f50"));
  rose.setColorAt(.46, QColor("#d6677d"));
  rose.setColorAt(1, QColor("#ffb6b3"));
  p.setBrush(rose);
  p.setPen(QPen(QColor("#9b4f59"), .85));
  p.drawPath(mouth);
  p.setPen(QPen(QColor("#fff5f6"), 1.3, Qt::SolidLine, Qt::RoundCap));
  p.drawLine(QPointF(-4, -.25), QPointF(4, -.25));
  p.restore();
  p.restore();
}
void companion(QPainter& p, const QImage& art, const Pose& pose) {
  p.save();
  p.translate(179 - 4 * pose.drift, 236 + 6 * pose.drift);
  p.rotate(4 * pose.drift - 5.);
  p.scale(.48, .48);
  p.translate(-235, -186);
  QPainterPath mask;
  mask.moveTo(105, 96);
  mask.lineTo(306, 96);
  mask.lineTo(362, 189);
  mask.lineTo(354, 213);
  mask.lineTo(326, 220);
  mask.lineTo(318, 250);
  mask.lineTo(224, 258);
  mask.lineTo(105, 277);
  mask.closeSubpath();
  piece(p, art, mask);
  p.restore();
}
void torso(QPainter& p, const QImage& art) {
  QPainterPath shape;
  shape.moveTo(315, 393);
  shape.lineTo(338, 377);
  shape.cubicTo(383, 360, 377, 293, 334, 270);
  shape.lineTo(330, 251);
  shape.lineTo(341, 225);
  shape.lineTo(366, 206);
  shape.lineTo(392, 199);
  shape.lineTo(406, 195);
  shape.lineTo(427, 169);
  shape.lineTo(474, 173);
  shape.lineTo(510, 195);
  shape.lineTo(524, 207);
  shape.lineTo(531, 220);
  shape.lineTo(551, 264);
  shape.lineTo(680, 360);
  shape.lineTo(673, 409);
  shape.lineTo(621, 409);
  shape.lineTo(600, 468);
  shape.lineTo(277, 468);
  shape.closeSubpath();
  piece(p, art, shape);
}
// The illustrated forearm is a separate texture. Keep the round lower fold
// attached at the elbow and articulate the hand just above the glove seam.
void sleeve(QPainter& p, const QImage& texture, const Pose& pose) {
  const double rest = 1. - pose.lift;
  p.save();
  p.translate(pose.upper.map(QPointF(314 - 11 * pose.lift, 306 + 22 * rest)));
  p.scale(.277, .277);
  p.rotate(-2. - 12.5 * pose.swing - 20. * rest + 2.4 * pose.release);
  p.translate(-202, -655);
  QPainterPath outer;
  outer.moveTo(0, 257);
  outer.lineTo(204, 283);
  outer.lineTo(273, 310);
  outer.lineTo(332, 340);
  outer.lineTo(319, 472);
  outer.lineTo(303, 518);
  outer.lineTo(306, 542);
  outer.cubicTo(385, 622, 350, 812, 278, 839);
  outer.lineTo(247, 850);
  outer.lineTo(0, 850);
  outer.closeSubpath();
  piece(p, texture, outer);
  // A narrow wrist behind the glove, partly hidden inside the cuff.
  QLinearGradient skin(207, 284, 203, 355);
  skin.setColorAt(0, QColor("#f5bec9"));
  skin.setColorAt(1, QColor("#ffdddf"));
  p.setPen(Qt::NoPen);
  p.setBrush(skin);
  p.drawRoundedRect(QRectF(204, 275, 61, 60), 19, 19);
  p.translate(236, 294);
  p.rotate(3. - 23. * pose.wrist - 9. * rest + 2.7 * pose.release);
  p.translate(-236, -294);
  QPainterPath hand;
  hand.moveTo(111, 11);
  hand.lineTo(368, 11);
  hand.lineTo(399, 183);
  hand.lineTo(397, 218);
  hand.lineTo(350, 255);
  hand.lineTo(291, 297);
  hand.lineTo(277, 319);
  hand.quadTo(244, 328, 201, 300);
  hand.lineTo(180, 284);
  hand.lineTo(101, 278);
  hand.closeSubpath();
  piece(p, texture, hand);
  p.restore();
}

void upperArm(QPainter& p, const Pose& pose) {
  const double d = 22 * (1. - pose.lift);
  p.save();
  QLinearGradient fabric(363, 262, 345, 355);
  fabric.setColorAt(0, QColor("#eaeaff"));
  fabric.setColorAt(.48, QColor("#fbfbff"));
  fabric.setColorAt(.79, QColor("#cbcbe7"));
  fabric.setColorAt(1, QColor("#a79fc4"));
  p.setPen(QPen(QColor("#766e87"), .9));
  p.setBrush(fabric);
  QPainterPath upper;
  // Pin the shoulder seam to the coat and move the lower fold with the
  // same elbow transform that carries the forearm texture.
  upper.moveTo(339, 248);
  upper.quadTo(pose.upper.map(QPointF(319, 264)),
               pose.upper.map(QPointF(297, 292 + d)));
  upper.lineTo(pose.upper.map(QPointF(299, 348 + d)));
  upper.cubicTo(pose.upper.map(QPointF(337, 381 + d)), QPointF(394, 336),
                QPointF(390, 266));
  upper.lineTo(382, 245);
  upper.closeSubpath();
  p.drawPath(upper);
  p.restore();
}
}  // namespace

UniRig::UniRig() {
  art = embeddedPng(101);
  waving = embeddedPng(102);
  if (art.size() != QSize(860, 960)) art = {};
}
void UniRig::paint(QPainter& p, double ms, QPointF origin, double scale) const {
  if (!ready()) return;
  const Pose pose(ms);
  p.save();
  p.translate(origin);
  p.scale(scale, scale);
  companion(p, art, pose);
  p.translate(0, 5 * (1. - smooth(0, 345, ms)) + 1.6 * pose.drift);
  // A small lean from the waist moves the shoulder by roughly three pixels.
  // The neck counter-rotates in Pose::turn, keeping the face steady.
  p.translate(452, 449);
  p.rotate(-.85 * pose.shoulder);
  p.translate(-452, -449);
  upperArm(p, pose);
  torso(p, art);
  head(p, art, pose);
  sleeve(p, waving, pose);
  p.restore();
}
}  // namespace chu::greeting
