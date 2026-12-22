#include "ui/widgets.h"
#include <QMenu>
#include <QSystemTrayIcon>

namespace chu {
void Window::restoreWindow() {
  QWidget* target = QApplication::activeModalWidget();
  if (!target) target = this;
  target->setWindowState(target->windowState() & ~Qt::WindowMinimized);
  target->show();
  target->raise();
  target->activateWindow();
}

bool Window::confirmExit() {
  if (!dirty()) return true;
  restoreWindow();
  return confirm(QString("退出 %1").arg(productName),
                 "还有未保存的更改，确定放弃并退出？");
}

void Window::closeEvent(QCloseEvent* event) {
  if (closeToTray && tray && tray->isVisible() &&
      QSystemTrayIcon::isSystemTrayAvailable() && !qApp->isSavingSession()) {
    event->ignore();
    hide();
    return;
  }
  if (!confirmExit()) {
    event->ignore();
    return;
  }
  if (tray) tray->hide();
  event->accept();
}

void Window::showEvent(QShowEvent* event) {
  QWidget::showEvent(event);
  // Wait for the main window so the splash cannot reopen a hidden window.
  if (tray) tray->show();
}

void Window::enableTray() {
  if (tray || windowIcon().isNull()) return;
  tray = new QSystemTrayIcon(windowIcon(), this);
  tray->setToolTip(productName);
  auto menu = new QMenu(this);
  menu->setMinimumWidth(200);
  tray->setContextMenu(menu);
  connect(tray, &QSystemTrayIcon::activated, this, [this](auto reason) {
    if (reason == QSystemTrayIcon::Trigger ||
        reason == QSystemTrayIcon::DoubleClick)
      restoreWindow();
  });

  auto showMain = menu->addAction("显示主窗口", this, &Window::restoreWindow);
  showMain->setIcon(windowIcon());
  menu->setDefaultAction(showMain);
  menu->addSeparator();
  auto launch = menu->addAction("启动游戏");
  auto music = menu->addAction("乐曲库");
  auto gallery = menu->addAction("游戏截图");
  auto folder = menu->addAction("打开截图目录");
  menu->addSeparator();
  auto capture = menu->addAction("结算自动截图");
  auto constants = menu->addAction("显示谱面定数");
  auto minimize = menu->addAction("关闭时最小化到托盘");
  for (auto action : {capture, constants, minimize}) action->setCheckable(true);
  menu->addSeparator();
  auto quit = menu->addAction(QString("退出 %1").arg(productName));

  auto busy = [this] {
    return QApplication::activeModalWidget() || !isEnabled() ||
           (isVisible() && !IsWindowEnabled(handle()));
  };
  auto sync = [=] {
    launch->setIcon(ui::symbol(0xe768, 16));
    music->setIcon(ui::symbol(0xe8d6, 16));
    gallery->setIcon(ui::symbol(0xeb9f, 16));
    folder->setIcon(ui::symbol(0xe8b7, 16));
    quit->setIcon(ui::symbol(0xe7e8, 16));
    const bool available = !busy();
    for (auto action : {launch, music, gallery, folder, capture})
      action->setEnabled(available && data);
    constants->setEnabled(available && data && data->app.valid());
    minimize->setEnabled(available);
    quit->setEnabled(available);
    capture->setChecked(resultCapture.enabled());
    constants->setChecked(runtimeHost.constantsEnabled());
    minimize->setChecked(closeToTray);
  };
  connect(menu, &QMenu::aboutToShow, this, sync);
  sync();

  // The game folder or active dialog may change while the menu is open.
  connect(menu, &QMenu::triggered, this, [=](QAction* action) {
    if (action == showMain) return;
    if (busy()) {
      restoreWindow();
      return;
    }
    ui::guard(this, [&] {
      if (action == quit) {
        if (!confirmExit()) return;
        tray->hide();
        // A hidden window cannot emit lastWindowClosed on exit.
        QCoreApplication::exit(0);
        return;
      }
      if (action == minimize) {
        saveText(local / L"close-to-tray.txt",
                 minimize->isChecked() ? "1" : "0");
        closeToTray = minimize->isChecked();
        return;
      }
      if (!data) return;
      if (action == capture) {
        setResultCapture(capture->isChecked());
      } else if (action == constants) {
        setConstants(constants->isChecked());
      } else if (action == folder) {
        openScreenshots();
      } else if (action == launch) {
        if (dirty() || !Ini{data->game.original}.server().ready() ||
            !ui::fileExists(launcher))
          restoreWindow();
        start();
      } else if (action == music || action == gallery) {
        const Page next = action == music ? Music : Gallery;
        if (next != page) navigate(next);
        restoreWindow();
      }
    });
    sync();
  });
}
}  // namespace chu
