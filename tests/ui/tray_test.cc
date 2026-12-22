#include "support.h"
#include "ui/widgets.h"
#include <QAction>
#include <QDialog>
#include <QDir>
#include <QMenu>
#include <QSystemTrayIcon>
#include <QTemporaryDir>

namespace chu::tests {
void trayTests() {
  QTemporaryDir scratch(QDir::currentPath() + "/build/tray-XXXXXX");
  check(scratch.isValid(), "isolated tray preferences");
  const Path base = scratch.path().toStdWString(), local = base / L"local";
  Window w(local);
  w.setAttribute(Qt::WA_DontShowOnScreen);
  w.enableTray();
  w.show();
  auto tray = w.findChild<QSystemTrayIcon*>();
  check(tray && tray->isVisible() && tray->contextMenu(), "tray on first show");
  auto menu = tray->contextMenu();
  auto action = [&menu](const QString& name) {
    for (auto item : menu->actions())
      if (item->text() == name) return item;
    throw std::runtime_error("missing tray action: " + name.toStdString());
  };
  menu->aboutToShow();
  auto gallery = action("游戏截图");
  auto capture = action("结算自动截图");
  auto minimize = action("关闭时最小化到托盘");
  auto quit = action("退出 uni-tool");
  check(action("显示主窗口")->isEnabled() && minimize->isChecked() &&
            quit->isEnabled(),
        "default tray actions");
  for (auto item : {action("启动游戏"), action("乐曲库"), gallery, capture,
                    action("打开截图目录"), action("显示谱面定数")})
    check(!item->isEnabled(), "game actions require a loaded folder");

  w.root = base / L"game";
  saveText(w.root / L"bin" / iniName, "[packinfo]\nversion=2.50.00\n");
  w.refresh();
  w.loading.wait();
  w.finish();
  menu->aboutToShow();
  check(gallery->isEnabled() && capture->isEnabled() && !capture->isChecked(),
        "tray actions refresh after scan");
  gallery->trigger();
  capture->trigger();
  settle();
  auto toggle = w.findChild<QAbstractButton*>("autoResultCapture");
  check(toggle && toggle->isChecked(), "tray updates gallery switch");
  if (QSystemTrayIcon::isSystemTrayAvailable()) {
    check(!w.close() && !w.isVisible() && tray->isVisible(), "close to tray");
    menu->aboutToShow();
    check(capture->isChecked(), "capture timer stays active in background");
    tray->activated(QSystemTrayIcon::Trigger);
    auto restored = w.findChild<QAbstractButton*>("autoResultCapture");
    check(w.isVisible() && restored == toggle && restored->isChecked(),
          "tray restores the same gallery and capture state");
  }
  toggle->click();
  menu->aboutToShow();
  check(!capture->isChecked(), "gallery updates tray switch");
  QDialog dialog(&w);
  dialog.setAttribute(Qt::WA_DontShowOnScreen);
  dialog.setWindowModality(Qt::ApplicationModal);
  dialog.show();
  menu->aboutToShow();
  check(!capture->isEnabled() && !minimize->isEnabled() && !quit->isEnabled(),
        "modal dialog blocks tray changes and exit");
  dialog.hide();
  menu->aboutToShow();
  minimize->trigger();
  check(w.close() && !tray->isVisible(), "normal close with preference off");
  Window next(local);
  next.setAttribute(Qt::WA_DontShowOnScreen);
  next.enableTray();
  next.show();
  tray = next.findChild<QSystemTrayIcon*>();
  check(tray && tray->contextMenu(), "tray after restart");
  menu = tray->contextMenu();
  menu->aboutToShow();
  minimize = action("关闭时最小化到托盘");
  check(!minimize->isChecked(), "close preference persists");
  minimize->trigger();
  tray->hide();
  check(minimize->isChecked() && next.close(), "normal close without tray");
}
}  // namespace chu::tests
