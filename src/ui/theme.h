#ifndef UNI_TOOL_SRC_UI_THEME_H_
#define UNI_TOOL_SRC_UI_THEME_H_

#include <QApplication>
#include <QPalette>
#include <QString>

namespace chu {
inline bool isDarkTheme() {
  return QApplication::palette().color(QPalette::Window).lightness() < 128;
}

// Use a full palette for Fusion-owned controls, popup lists and modal dialogs.
// The window stylesheet supplies the application-specific shapes and badges.
inline QPalette themePalette(bool dark) {
  QPalette p;
  auto set = [&](QPalette::ColorRole role, const char* lightColor,
                 const char* darkColor) {
    p.setColor(role, QColor(dark ? darkColor : lightColor));
  };
  set(QPalette::Window, "#f5f7fa", "#111722");
  set(QPalette::Base, "#ffffff", "#1d2634");
  set(QPalette::Button, "#ffffff", "#1d2634");
  set(QPalette::AlternateBase, "#f1f4f8", "#243044");
  set(QPalette::WindowText, "#263244", "#e6edf7");
  set(QPalette::Text, "#263244", "#e6edf7");
  set(QPalette::ButtonText, "#364456", "#d4e0f0");
  set(QPalette::PlaceholderText, "#617085", "#a5b5cb");
  set(QPalette::Highlight, "#2466d5", "#2769d8");
  p.setColor(QPalette::HighlightedText, Qt::white);
  set(QPalette::Link, "#1556b1", "#94c3ff");
  set(QPalette::LinkVisited, "#6159ad", "#b9b3ff");
  set(QPalette::ToolTipBase, "#ffffff", "#273548");
  set(QPalette::ToolTipText, "#263244", "#e6edf7");
  set(QPalette::Light, "#ffffff", "#48576b");
  set(QPalette::Midlight, "#e4eaf2", "#324054");
  set(QPalette::Mid, "#cbd4e1", "#3c485c");
  set(QPalette::Dark, "#91a1b8", "#18202c");
  set(QPalette::Shadow, "#516078", "#090e17");
  set(QPalette::BrightText, "#a82f38", "#ff999e");
  for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText,
                    QPalette::PlaceholderText})
    p.setColor(QPalette::Disabled, role, QColor(dark ? "#8897ad" : "#758397"));
  p.setColor(QPalette::Disabled, QPalette::Highlight,
             QColor(dark ? "#364864" : "#c2d4ec"));
  return p;
}

inline QString themeStyleSheet() {
  QString rules = QString::fromLatin1(R"CHU(
QWidget {color:palette(window-text);font-family:"Microsoft YaHei UI";font-size:13px;}
QWidget#window, QFrame#page, QScrollArea, QDialog {background:palette(window);border:0;}
QFrame#sidebar {background:@sidebar;border-right:1px solid @line;}
QFrame#header {background:palette(base);border-bottom:1px solid @line;}
QFrame#footer {background:palette(base);border-top:1px solid @line;}
QFrame#card {background:palette(base);border:1px solid palette(mid);border-radius:10px;}
QFrame#card[photoSelected="true"] {background:@selected;border-color:palette(highlight);}
QFrame#launchPane {background:@pane;border-left:1px solid @line;border-bottom-right-radius:10px;}
QFrame#line {background:@line;border:0;}
QLabel {background:transparent;border:0;}
QLabel#brand {font-size:16px;font-weight:700;}
QLabel#caption {font-size:11px;color:@muted;}
QLabel#group {font-size:11px;color:@muted;font-weight:600;padding-left:12px;}
QLabel#top {font-size:15px;font-weight:600;}
QLabel#title {font-size:25px;font-weight:700;}
QLabel#hint {font-size:13px;color:@muted;}
QLabel#muted, QLabel#serverHelp {font-size:12px;color:@muted;}
QLabel#bold {font-size:13px;font-weight:600;}
QLabel#value {font-size:19px;font-weight:700;}
QLabel#cardTitle {font-size:15px;font-weight:600;}
QLabel#good, QLabel#pending, QLabel#local {font-size:12px;padding:0 10px;border-radius:7px;font-weight:600;}
QLabel#good {color:@good;background:@positive;}
QLabel#pending {color:@warn;background:@warning;}
QLabel#local {color:palette(link);background:@selected;}
QLabel#alert {color:@warn;background:@warning;border:1px solid @caution;border-radius:8px;padding:12px;}
QLabel#gameGlyph {background:@violet;border-radius:10px;}
QLabel#hookGlyph {background:@selected;border-radius:10px;}
QLabel#driverGlyph {background:@positive;border-radius:10px;}
QPushButton {background:palette(button);border:1px solid palette(mid);border-radius:7px;padding:0 12px;font-size:13px;color:palette(button-text);}
QPushButton:hover {background:palette(alternate-base);border-color:@outline;}
QPushButton:focus {border-color:@focus;}
QPushButton:pressed {background:@selected;}
QPushButton:disabled, QLineEdit:disabled, QComboBox:disabled, QSpinBox:disabled, QDoubleSpinBox:disabled {
    background:palette(alternate-base);border-color:@line;color:@disabled;
}
QPushButton#primary, QPushButton#resourceApply, QPushButton#saveOffsets, QPushButton#confirmDriver {
    background:palette(highlight);border-color:palette(highlight);color:white;font-weight:600;
}
QPushButton#primary:hover, QPushButton#resourceApply:hover, QPushButton#saveOffsets:hover,
QPushButton#confirmDriver:hover, QPushButton#launch:hover {background:@hover;border-color:@hover;}
QPushButton#primary:pressed, QPushButton#resourceApply:pressed, QPushButton#saveOffsets:pressed,
QPushButton#confirmDriver:pressed, QPushButton#launch:pressed {background:@pressed;border-color:@pressed;}
QPushButton#primary:disabled, QPushButton#resourceApply:disabled, QPushButton#saveOffsets:disabled, QPushButton#confirmDriver:disabled {
    background:palette(alternate-base);border-color:@line;color:@disabled;
}
QPushButton#nav {background:transparent;border:1px solid transparent;text-align:left;border-radius:8px;padding-left:13px;color:palette(button-text);font-size:14px;}
QPushButton#nav:hover, QPushButton#flat:hover {background:palette(alternate-base);}
QPushButton#nav:checked {background:@selected;color:palette(link);border:1px solid @accentEdge;font-weight:600;}
QPushButton#nav:focus {border-color:@focus;}
QPushButton#nav:disabled {color:@disabled;}
QPushButton#flat {border:0;background:transparent;padding:0 6px;color:@muted;}
QPushButton#quick {text-align:left;padding-left:15px;}
QPushButton#launch {background:palette(highlight);border-color:palette(highlight);border-radius:10px;}
QPushButton#primary:focus, QPushButton#resourceApply:focus, QPushButton#saveOffsets:focus,
QPushButton#launch:focus {border-color:@accentEdge;}
QLabel#launchTitle {color:white;font-size:23px;font-weight:700;}
QLabel#launchHint {color:#edf5ff;font-size:12px;}
QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox {background:palette(base);border:1px solid palette(mid);border-radius:7px;padding:5px 9px;selection-color:white;selection-background-color:palette(highlight);}
QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus {border-color:@focus;}
QFrame#stepper {background:palette(base);border:1px solid palette(mid);border-radius:7px;}
QPushButton#step {font-size:17px;background:transparent;border:0;padding:0;color:palette(button-text);}
QPushButton#step:hover {background:@selected;color:palette(link);}
QPushButton#step:disabled {color:@disabled;}
QSpinBox, QDoubleSpinBox {padding:1px;border:0;border-left:1px solid @line;border-right:1px solid @line;border-radius:0;font-weight:600;}
QComboBox {padding-right:27px;}
QComboBox#themeMode {font-size:12px;padding:3px 24px 3px 7px;}
QComboBox::drop-down {width:26px;border:none;background:transparent;}
QComboBox QAbstractItemView, QListView {background:palette(base);color:palette(text);selection-color:palette(link);selection-background-color:@selected;}
QTableWidget {background:palette(base);gridline-color:@line;border:1px solid palette(mid);border-radius:9px;selection-background-color:@selected;selection-color:palette(link);outline:0;}
QTableWidget::item {border:0;border-bottom:1px solid @line;padding:0 6px;}
QTableWidget::item:hover:!selected {background:@rowHover;}
QTableWidget::item:selected {background:@selected;color:palette(link);}
QHeaderView {background:transparent;}
QHeaderView::section {background:palette(alternate-base);color:@muted;border:0;border-bottom:1px solid @line;font-size:12px;padding:8px 3px;font-weight:600;}
QScrollBar:vertical {background:transparent;width:10px;margin:3px 1px;}
QScrollBar:horizontal {background:transparent;height:10px;margin:1px 3px;}
QScrollBar::handle:vertical {background:@thumb;border-radius:4px;min-height:36px;}
QScrollBar::handle:horizontal {background:@thumb;border-radius:4px;min-width:36px;}
QScrollBar::handle:hover {background:@outline;}
QScrollBar::add-page, QScrollBar::sub-page {background:transparent;}
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {height:0;}
QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal {width:0;}
QToolTip {background:palette(tool-tip-base);color:palette(tool-tip-text);border:1px solid palette(mid);padding:4px;}
)CHU");
  // Styles that have no equivalent QPalette role.
  struct Tone {
    const char *key, *light, *dark;
  };
  static constexpr Tone tones[] = {
      {"@sidebar", "#f6f8fb", "#161f2b"},
      {"@pane", "#fafbfc", "#1a2330"},
      {"@line", "#e0e6ee", "#303d50"},
      {"@muted", "#617085", "#a5b5cb"},
      {"@good", "#137854", "#66dfb5"},
      {"@positive", "#e1f6ef", "#183e39"},
      {"@warning", "#fff2da", "#47351f"},
      {"@warn", "#94520e", "#ffc977"},
      {"@caution", "#f3d4aa", "#6b502d"},
      {"@violet", "#eeeaff", "#372e59"},
      {"@outline", "#94a2b6", "#758aa7"},
      {"@focus", "#2466d5", "#72aeff"},
      {"@hover", "#1958bd", "#3175df"},
      {"@pressed", "#154c9f", "#225ab5"},
      {"@disabled", "#758397", "#8897ad"},
      {"@selected", "#e5efff", "#1d3a62"},
      {"@accentEdge", "#a8cafa", "#365f92"},
      {"@rowHover", "#f1f6ff", "#21324a"},
      {"@thumb", "#c6d0de", "#45556c"},
  };
  const bool dark = isDarkTheme();
  for (const auto& tone : tones)
    rules.replace(QLatin1String(tone.key),
                  QLatin1String(dark ? tone.dark : tone.light));
  return rules;
}
}  // namespace chu

#endif  // UNI_TOOL_SRC_UI_THEME_H_
