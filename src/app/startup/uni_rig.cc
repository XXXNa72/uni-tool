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
}  // namespace

double wave(double ms) {
  // Each stroke turns with zero velocity. The hand travels a little faster
  // on the way out and takes its time coming back across the shoulder.
  return smooth(waveStartMs, firstPeakMs, ms) -
         .94 * smooth(firstPeakMs, returnMs, ms) +
         .76 * smooth(returnMs, waveEndMs, ms);
}

double blink(double ms) {
  // The lids close quickly on the nod and take longer to reopen.
  return smooth(748, 820, ms) - smooth(855, 978, ms);
}

namespace {
struct Pose {
  double swing, wrist, curl, follow, smile, lids;
  double turn, lean, height, hair, drift, floatX;
  QTransform upper;
  explicit Pose(double ms) {
    // Sample the chain at absolute times so a late frame never changes the
    // motion. The elbow leads, then the forearm, palm and fingertips follow.
    const double raise = smooth(0, 390, ms);
    const double prepare = smooth(0, 120, ms) - smooth(120, 325, ms);
    const double settle = smooth(1560, 1930, ms);
    const double elbow = wave(ms + 84);
    const double palm = wave(ms - wristLagMs);
    const double tips = wave(ms - wristLagMs - 54);
    swing = -3.5 + 3.1 * prepare - 15.8 * wave(ms) + 1.8 * settle;
    wrist = 3. + 4.4 * prepare - 26. * palm + 2.6 * settle;
    follow = 13. * (palm - tips);
    curl = .9 * (1. - raise) + .55 * (1. - tips) + .36 * settle;
    upper.translate(362, 244 + 13 * (1. - raise) - 3. * elbow + 5. * settle)
        .rotate(4.6 * elbow - 1.7 * settle)
        .translate(-362, -244);

    // A single weight shift, with a small nod between the two waves.
    const double nod = smooth(595, 872, ms) - smooth(872, 1210, ms);
    lean = 1.1 - 2.9 * smooth(0, 565, ms) + 2.55 * smooth(640, 1490, ms) -
           .55 * settle;
    height = 6. - 10. * raise + 6. * nod + 3. * settle;
    auto tilt = [](double t) {
      return 2.6 - 7.1 * smooth(55, 620, t) + 8.4 * smooth(645, 1450, t) -
             1.9 * smooth(1450, 1920, t);
    };
    turn = tilt(ms);
    hair = 1.45 * (tilt(ms - 140) - turn);
    lids = blink(ms);
    smile = .26 + .72 * smooth(65, 415, ms) - .27 * nod -
            .44 * smooth(1510, 1940, ms);
    drift = std::sin(ms * .0044 - .55);
    floatX = std::cos(ms * .0036 + .4);
  }
};
void piece(QPainter& p, const QImage& art, const QPainterPath& mask,
           double sourceScale = 1.) {
  p.save();
  p.setClipPath(mask, Qt::IntersectClip);
  const auto area = mask.boundingRect();
  p.drawImage(area, art, QRectF(area.topLeft() * sourceScale,
                                area.size() * sourceScale));
  p.restore();
}

// Move the eyelids over the original irises. The eyes themselves remain fixed
// in the head, including the highlights, throughout the blink.
void eyelid(QPainter& p, QPointF center, bool right, double closed) {
  if (closed <= 0.) return;
  p.save();
  p.translate(center);
  p.rotate(right ? 6. : -6.);
  if (right) p.scale(-1, 1);
  p.setOpacity(smooth(0., .28, closed));
  const QPointF outer(-16.7, .6 + 4.6 * closed);
  const QPointF inner(11.2, -3.5 + 7.6 * closed);
  QPainterPath lash(outer);
  lash.cubicTo(-10, -12 + 10.1 * closed, 4, -13.4 + 10.4 * closed,
               inner.x(), inner.y());
  auto opening = lash;
  opening.cubicTo(10 - 6 * closed, 11.8 - 14.8 * closed,
                  -12 + 2 * closed, 16. - 17.9 * closed,
                  outer.x(), outer.y());
  QPainterPath lid;
  lid.moveTo(-19.5, -2.);
  lid.cubicTo(-12., -8., -9., -16., 2., -13.);
  lid.quadTo(14., -10., 14., 0.);
  lid.quadTo(15., 14., -3., 13.);
  lid.quadTo(-18., 13., -19.5, -2.);
  lid.addPath(opening);
  QLinearGradient skin(0, -13.5, 0, 13.);
  skin.setColorAt(0, QColor(252, 211, 219, 0));
  skin.setColorAt(.12, QColor("#f3cad0"));
  skin.setColorAt(.54, QColor("#ffdde3"));
  skin.setColorAt(.88, QColor("#ffe4eb"));
  skin.setColorAt(1, QColor(255, 228, 235, 0));
  p.fillPath(lid, skin);
  lash.cubicTo(5., -9.6 + 8.5 * closed, -5., -13. + 12.3 * closed,
               -16., outer.y() + 1.8);
  lash.lineTo(-19.6, outer.y() - 1.4);
  lash.lineTo(-16.6, outer.y() - .4);
  lash.lineTo(-17.7, outer.y() - 2.7);
  lash.lineTo(-14.7, outer.y() - 2.);
  QLinearGradient ink(-16., 0., 11., 0.);
  ink.setColorAt(0., QColor("#412236"));
  ink.setColorAt(.66, QColor("#59293d"));
  ink.setColorAt(1., QColor("#a25968"));
  p.setPen(QPen(QBrush(ink), .85, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
  p.setBrush(ink);
  p.drawPath(lash);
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
  // Let the loose ends trail a head turn. The overlap is inside the solid
  // part of each lock so there is no exposed seam at a change of direction.
  auto lock = [&](QRectF bounds, QPointF root, double angle) {
    p.save();
    p.translate(root);
    p.rotate(angle);
    p.translate(-root);
    p.setClipRect(bounds, Qt::IntersectClip);
    piece(p, art, hair);
    p.restore();
  };
  lock({341, 96, 49, 117}, {388, 104}, pose.hair);
  lock({513, 94, 64, 122}, {514, 102}, pose.hair * .86);
  QPainterPath fixed;
  fixed.setFillRule(Qt::WindingFill);
  fixed.addRect(343, -1, 224, 101);
  fixed.addRect(385, 98, 133, 117);
  piece(p, art, hair.intersected(fixed));
  eyelid(p, {428.2, 129}, false, pose.lids);
  eyelid(p, {475.2, 131.5}, true, pose.lids);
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
  p.translate(173 + 5 * pose.floatX, 236 - 9 * pose.drift);
  p.rotate(4 * pose.floatX - 5.);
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
  p.save();
  p.translate(pose.upper.map(QPointF(303, 306)));
  p.scale(.277, .277);
  p.rotate(pose.swing);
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
  piece(p, texture, outer, .5);
  // A narrow wrist behind the glove, partly hidden inside the cuff.
  QLinearGradient skin(207, 284, 203, 355);
  skin.setColorAt(0, QColor("#f5bec9"));
  skin.setColorAt(1, QColor("#ffdddf"));
  p.setPen(Qt::NoPen);
  p.setBrush(skin);
  p.drawRoundedRect(QRectF(204, 275, 61, 60), 19, 19);
  p.translate(236, 294);
  p.rotate(pose.wrist);
  p.translate(-236, -294);
  // Rotate at the glove openings rather than stretching the palm. The outer
  // fingers relax most, and fan out slightly as the wrist reverses.
  auto finger = [&](QPointF base, double curl, const QPolygonF& outline) {
    QPainterPath tip;
    tip.addPolygon(outline);
    p.save();
    p.translate(base);
    p.rotate(curl * pose.curl + pose.follow);
    p.translate(-base);
    piece(p, texture, tip, .5);
    p.restore();
  };
  finger({211, 165}, 4.1,
         {{140, 74}, {187, 64}, {230, 159}, {198, 176}});
  finger({245, 151}, 1.4,
         {{201, 25}, {262, 25}, {261, 151}, {231, 156}});
  finger({278, 148}, -.85,
         {{264, 20}, {309, 23}, {293, 153}, {262, 148}});
  finger({311, 162}, -3.8,
         {{328, 53}, {378, 57}, {325, 173}, {295, 156}});
  QPainterPath hand;
  hand.moveTo(178, 164);
  hand.lineTo(215, 154);
  hand.lineTo(231, 165);
  hand.lineTo(229, 145);
  hand.lineTo(260, 140);
  hand.lineTo(261, 157);
  hand.lineTo(264, 139);
  hand.lineTo(293, 143);
  hand.lineTo(292, 162);
  hand.lineTo(302, 146);
  hand.lineTo(337, 162);
  hand.lineTo(399, 183);
  hand.lineTo(397, 218);
  hand.lineTo(350, 255);
  hand.lineTo(291, 297);
  hand.lineTo(277, 319);
  hand.quadTo(244, 328, 201, 300);
  hand.lineTo(180, 284);
  hand.lineTo(101, 278);
  hand.closeSubpath();
  piece(p, texture, hand, .5);
  p.restore();
}

void upperArm(QPainter& p, const Pose& pose) {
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
               pose.upper.map(QPointF(297, 292)));
  upper.lineTo(pose.upper.map(QPointF(299, 348)));
  upper.cubicTo(pose.upper.map(QPointF(337, 381)), QPointF(394, 336),
                QPointF(390, 266));
  upper.lineTo(382, 245);
  upper.closeSubpath();
  p.drawPath(upper);
  p.restore();
}
}  // namespace

UniRig::UniRig() {
  art = embeddedPng(101);
  const auto glove = embeddedPng(102);
  // At window scale the source is reduced almost fivefold. Prefilter before
  // rotating, otherwise thin finger outlines shimmer from frame to frame.
  if (glove.size() == QSize(402, 850))
    waving = glove.scaled(201, 425, Qt::IgnoreAspectRatio,
                          Qt::SmoothTransformation);
  if (art.size() != QSize(860, 960)) art = {};
}
void UniRig::paint(QPainter& p, double ms, QPointF origin, double scale) const {
  if (!ready()) return;
  const Pose pose(ms);
  p.save();
  p.translate(origin);
  p.scale(scale, scale);
  companion(p, art, pose);
  p.translate(0, pose.height);
  p.translate(452, 449);
  p.rotate(pose.lean);
  p.translate(-452, -449);
  upperArm(p, pose);
  torso(p, art);
  head(p, art, pose);
  sleeve(p, waving, pose);
  p.restore();
}
}  // namespace chu::greeting
