#ifndef UNI_TOOL_SRC_UI_WIDGETS_H_
#define UNI_TOOL_SRC_UI_WIDGETS_H_

#include "ui/ui.h"
#include "ui/theme.h"
#include <QAbstractButton>
#include <QSpinBox>
#include <QFrame>
#include <QPainter>
#include <QPainterPath>
#include <QHeaderView>
#include <QMessageBox>
#include <QStyle>
#include <QShortcut>
#include <QImageReader>

namespace chu::ui {
using Action = std::function<void()>;
inline QString q(const W& w) { return QString::fromStdWString(w); }
inline QString q(const S& s) { return QString::fromStdString(s); }
inline QString number(size_t n) {
  return QLocale(QLocale::English).toString(qulonglong(n));
}
inline QPixmap symbol(int code, int size = 17, QColor color = {}) {
  if (!color.isValid())
    color = QApplication::palette().color(QPalette::PlaceholderText);
  QPixmap px(size * 2, size * 2);
  px.fill(Qt::transparent);
  QPainter p(&px);
  p.setRenderHint(QPainter::TextAntialiasing);
  if (code == 0xe8b7 || code == 0xe838) {
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(size / 12., size / 12.);
    p.setPen(QPen(color, 1.65, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    QPainterPath path;
    path.moveTo(2, 18);
    path.lineTo(2, 6);
    path.quadTo(2, 4, 4, 4);
    path.lineTo(9, 4);
    path.lineTo(11.5, 7);
    path.lineTo(20, 7);
    path.quadTo(22, 7, 22, 9);
    path.lineTo(22, 18);
    path.quadTo(22, 20, 20, 20);
    path.lineTo(4, 20);
    path.quadTo(2, 20, 2, 18);
    path.closeSubpath();
    p.drawPath(path);
    p.drawLine(2, 10, 22, 10);
    p.end();
    px.setDevicePixelRatio(2);
    return px;
  }
  QFont font("Segoe MDL2 Assets");
  font.setPixelSize(size * 2 - 2);
  p.setFont(font);
  p.setPen(color);
  p.drawText(px.rect(), Qt::AlignCenter, QString(QChar(ushort(code))));
  p.end();
  px.setDevicePixelRatio(2);
  return px;
}
inline QLabel* label(QString str, const char* role = "text") {
  auto l = new QLabel(str);
  l->setTextFormat(Qt::PlainText);
  l->setObjectName(role);
  return l;
}
inline void refreshGlyph(QLabel* label) {
  auto color = label->property("glyphColor").value<QColor>();
  if (isDarkTheme() && color.isValid() && color.lightness() < 150)
    color = color.lighter(175);
  label->setPixmap(symbol(label->property("glyphCode").toInt(),
                          label->property("glyphSize").toInt(), color));
}
inline QLabel* glyph(int code, int size = 18, const char* color = nullptr) {
  auto l = label({});
  l->setProperty("glyphCode", code);
  l->setProperty("glyphSize", size);
  l->setProperty("glyphColor", color ? QColor(color) : QColor());
  refreshGlyph(l);
  l->setAlignment(Qt::AlignCenter);
  l->setFixedSize(size, size);
  return l;
}
inline QFrame* box(const char* type = "card") {
  auto w = new QFrame;
  w->setObjectName(type);
  return w;
}
inline QVBoxLayout* column(QWidget* w = nullptr, int pad = 0, int gap = 0) {
  auto l = new QVBoxLayout(w);
  l->setContentsMargins(pad, pad, pad, pad);
  l->setSpacing(gap);
  return l;
}
inline QHBoxLayout* row(QWidget* w = nullptr, int pad = 0, int gap = 10) {
  auto l = new QHBoxLayout(w);
  l->setContentsMargins(pad, pad, pad, pad);
  l->setSpacing(gap);
  return l;
}
inline QVBoxLayout* pair(QString text, QString hint,
                         const char* role = "bold") {
  auto l = column(nullptr, 0, 3);
  l->addWidget(label(text, role));
  if (!hint.isEmpty()) l->addWidget(label(hint, "muted"));
  return l;
}
inline QLabel* pill(QString text, bool ok = true) {
  auto l = label(text, ok ? "good" : "pending");
  l->setAlignment(Qt::AlignCenter);
  l->setFixedHeight(24);
  return l;
}
inline QFrame* line() {
  auto w = box("line");
  w->setFixedHeight(1);
  return w;
}
inline void guard(QWidget* parent, const Action& fn) {
  try {
    fn();
  } catch (const std::exception& e) {
    QMessageBox::warning(parent->window(), productName,
                         QString::fromUtf8(e.what()));
  }
}
inline QPushButton* button(QString text, Action fn = {}, int code = 0,
                           const char* role = "standard") {
  auto b = new QPushButton(text);
  b->setObjectName(role);
  b->setCursor(Qt::PointingHandCursor);
  b->setFixedHeight(34);
  if (code) {
    if (QString(role) == "primary")
      b->setIcon(symbol(code, 16, Qt::white));
    else {
      b->setProperty("symbolCode", code);
      b->setIcon(symbol(code, 16));
    }
    b->setIconSize({16, 16});
  }
  if (fn)
    QObject::connect(b, &QPushButton::clicked, b, [b, fn] { guard(b, fn); });
  return b;
}
inline QHBoxLayout* cardTitle(QVBoxLayout* layout, QString text, int code = 0,
                              QString meta = {}) {
  auto r = row(nullptr, 0, 9);
  r->setContentsMargins(16, 13, 16, 13);
  if (code) r->addWidget(glyph(code, 19));
  r->addWidget(label(text, "cardTitle"));
  r->addStretch();
  if (!meta.isEmpty()) r->addWidget(label(meta, "muted"));
  layout->addLayout(r);
  layout->addWidget(line());
  return r;
}
inline QVBoxLayout* group(QVBoxLayout* parent, QString title, int icon,
                          QString meta = {}) {
  auto card = box();
  parent->addWidget(card);
  auto layout = column(card);
  cardTitle(layout, title, icon, meta);
  return layout;
}
class FilterBox : public QComboBox {
 public:
  void paintEvent(QPaintEvent* event) override {
    QComboBox::paintEvent(event);
    QPainter p(this);
    p.drawPixmap(width() - 22, (height() - 13) / 2, symbol(0xe70d, 13));
  }
};
class Toggle final : public QAbstractButton {
 public:
  Toggle(QString name, bool state, std::function<void(bool)> fn) {
    setFixedSize(40, 24);
    setAccessibleName(name);
    setCheckable(true);
    setChecked(state);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::StrongFocus);
    connect(this, &QAbstractButton::toggled, this,
            [this, fn](bool on) { guard(this, [&] { fn(on); }); });
  }
  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    if (!isEnabled()) p.setOpacity(.47);
    QColor track = isChecked()
                       ? QApplication::palette().color(QPalette::Highlight)
                       : QColor(isDarkTheme() ? "#596a82" : "#aab8ca");
    if (underMouse() && isEnabled())
      track = isDarkTheme() ? track.lighter(115) : track.darker(112);
    p.setBrush(track);
    p.drawRoundedRect(QRectF(2, 2, 36, 20), 10, 10);
    p.setBrush(Qt::white);
    p.drawEllipse(QRectF(isChecked() ? 20 : 4, 4, 16, 16));
    if (hasFocus()) {
      p.setBrush(Qt::NoBrush);
      p.setPen(QPen(QApplication::palette().color(QPalette::Link), 1));
      p.drawRoundedRect(QRectF(.5, .5, 39, 23), 12, 12);
    }
  }
};
inline void option(QVBoxLayout* layout, const QString& text,
                   const QString& hint, QWidget* control, bool last = false) {
  auto r = row(nullptr, 0, 10);
  r->setContentsMargins(16, 12, 16, 12);
  r->addLayout(pair(text, hint), 1);
  r->addWidget(control);
  layout->addLayout(r);
  if (!last) layout->addWidget(line());
}
inline QWidget* stepper(QAbstractSpinBox* s) {
  auto frame = box("stepper");
  auto r = row(frame, 0, 0);
  auto down = button("−", [s] { s->stepDown(); }, 0, "step");
  auto up = button("+", [s] { s->stepUp(); }, 0, "step");
  down->setFixedSize(28, 30);
  up->setFixedSize(28, 30);
  down->setAccessibleName("减少" + s->accessibleName());
  up->setAccessibleName("增加" + s->accessibleName());
  r->addWidget(down);
  r->addWidget(s);
  r->addWidget(up);
  frame->setFixedSize(s->width() + 59, 32);
  return frame;
}
inline QSpinBox* spin(int min, int max, int value) {
  auto s = new QSpinBox;
  s->setRange(min, max);
  s->setValue(value);
  s->setAlignment(Qt::AlignCenter);
  s->setButtonSymbols(QAbstractSpinBox::NoButtons);
  s->setFixedSize(38, 30);
  s->setKeyboardTracking(false);
  return s;
}
inline bool fileExists(const Path& p) {
  std::error_code ec;
  return !p.empty() && fs::is_regular_file(p, ec);
}
struct DriverStatus {
  QString text;
  bool configured, ready;
};
inline DriverStatus driverStatus(const Game& g) {
  const auto io = g.ini.get("chuniio", "path");
  if (io.empty()) return {"未选择", false, false};
  const auto file = (g.bin / wide(io)).lexically_normal();
  if (!fileExists(file)) return {"未找到", true, false};
  if (lower(file.parent_path()) != lower(g.bin)) return {"待导入", true, false};
  return {"已找到", true, true};
}
}  // namespace chu::ui

#endif  // UNI_TOOL_SRC_UI_WIDGETS_H_
