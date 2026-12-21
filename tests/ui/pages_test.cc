#include "support.h"
#include "ui/widgets.h"
#include <QElapsedTimer>
#include <QEventLoop>
#include <QScrollBar>
#include <QDialog>
#include <QListView>
#include <iostream>

namespace chu::tests {
static void selectResources(Window& w) {
  // Wait for the worker's result while continuing to serve the UI event loop.
  QElapsedTimer elapsed;
  elapsed.start();
  QEventLoop waiting;
  QTimer poll;
  QObject::connect(&poll, &QTimer::timeout, &waiting, [&] {
    auto packs = w.findChild<QComboBox*>("resourcePack");
    if ((packs && packs->isEnabled()) || elapsed.elapsed() >= 120000)
      waiting.quit();
  });
  poll.start(30);
  waiting.exec();
  poll.stop();
  auto packs = w.findChild<QComboBox*>("resourcePack");
  check(packs && packs->isEnabled() && packs->count() > 0,
        "resource scan completed");
  auto all = w.findChild<QPushButton*>("resourceSelectAll");
  auto apply = w.findChild<QPushButton*>("resourceApply");
  check(all && apply && all->isVisible() && apply->isVisible(),
        "resource controls visible");
  if (all->isEnabled()) all->click();
  settle();
  check(!w.dirty(),
        "resource selection leaves the game and settings unchanged");
  if (apply->isEnabled() && w.width() >= 1100) {
    bool preview = false;
    QTimer::singleShot(50, &w, [&] {
      auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
      if (!dialog) return;
      auto* files = dialog->findChild<QListView*>();
      preview = dialog->objectName() == "resourcePreview" && files &&
                files->model() && files->model()->rowCount() > 0;
      if (preview) dialog->grab().save("build/views/resource-preview.png");
      dialog->reject();
    });
    apply->click();
    check(preview && !w.dirty() && apply->isEnabled(),
          "resource preview cancels without edits");
  }
  for (auto* button : {all, apply}) {
    const int x = button->mapTo(&w, QPoint(0, 0)).x();
    check(x >= 0 && x + button->width() <= w.width(),
          "resource button clipped horizontally");
    check(button->width() >=
              button->fontMetrics().horizontalAdvance(button->text()),
          "resource button text clipped");
  }
}

void render(Window& w, const Path& folder) {
  fs::create_directories(folder);
  w.setAttribute(Qt::WA_DontShowOnScreen);
  w.show();
  settle();
  auto mode = w.findChild<QComboBox*>("themeMode");
  check(mode != nullptr, "theme selector");
  auto& game = w.data->game;
  auto package = QString::fromStdString(game.ini.get("packinfo", "pack"));
  auto driver = QString::fromStdString(game.ini.get("chuniio", "path"));
  auto visibleText = [&](QString value) {
    if (!package.isEmpty() && package.size() > 3)
      check(!value.contains(package, Qt::CaseInsensitive),
            "package branding visible");
    if (!driver.isEmpty())
      check(!value.contains(driver, Qt::CaseInsensitive),
            "driver name visible");
    auto id = game.ini.server().id;
    if (validId(id))
      check(!value.contains(QString::fromStdString(id)), "unmasked id");
  };
  for (auto dim : {QSize(1180, 780), QSize(960, 620)}) {
    mode->setCurrentIndex(dim.width() >= 1100 ? 1 : 2);
    w.resize(dim);
    settle();
    for (int i = 0; i < PageCount; ++i) {
      w.navigate(Page(i));
      settle();
      if (i == Resources) selectResources(w);
      auto scroll = w.findChild<QScrollArea*>();
      check(scroll && scroll->widget(), "empty page");
      if (scroll->horizontalScrollBar()->maximum() > 0)
        std::cerr << "Width overflow " << i << " -> "
                  << scroll->horizontalScrollBar()->maximum() << "\n";
      check(scroll->horizontalScrollBar()->maximum() == 0,
            "horizontal clipping");
      visibleText(w.windowTitle());
      for (auto l : w.findChildren<QLabel*>())
        if (l->isVisible()) {
          visibleText(l->text());
          check(l->width() > 0 && l->height() > 0, "missing label area");
        }
      for (auto b : w.findChildren<QAbstractButton*>())
        if (b->isVisible()) {
          visibleText(b->text());
          visibleText(b->toolTip());
          check(b->width() > 0 && b->height() > 0, "missing button area");
        }
      if (i == Settings) {
        auto server = w.findChild<QLineEdit*>("serverAddress");
        auto id = w.findChild<QLineEdit*>("keychipId");
        check(server && id &&
                  server->text().toStdString() == game.ini.server().address &&
                  id->text().toStdString() == game.ini.server().id,
              "read server from game INI");
        check(id->echoMode() == QLineEdit::Password,
              "serial hidden by default");
        auto show = w.findChild<QPushButton*>("showKeychip");
        check(show != nullptr, "reveal button");
        show->click();
        check(id->echoMode() == QLineEdit::Normal, "show serial");
        show->click();
        check(id->echoMode() == QLineEdit::Password, "hide serial");
        check(!w.dirty(), "display changes are not config changes");
      }
      if (i != Gallery && i != Settings) {
        auto path =
            folder / (to_wstring(dim.width()) + L"-" + to_wstring(i) + L".png");
        check(w.grab().save(QString::fromStdWString(path.wstring())),
              "render page");
      }
    }
  }
  w.navigate(Music);
  settle();
  auto s = w.findChild<QLineEdit*>("search");
  check(s != nullptr, "search input");
  s->setText("nora2r");
  check(!w.filtered.empty(), "artist search");
  s->setText("ZZZ___MISSING_QUERY");
  check(w.filtered.empty(), "no match");
  s->clear();
  check(w.filtered.size() == w.data->catalog.songs.size(), "clear search");
  w.navigate(ModPage);
  settle();
  auto control = w.findChild<QAbstractButton*>("app0");
  check(control != nullptr, "audio control");
  auto& app = w.data->app;
  int old = app.values.front();
  control->click();
  check(w.dirty() && app.values.front() != old, "mod toggle");
  auto count = w.findChild<QSpinBox*>("tracks");
  check(count != nullptr, "tracks control");
  count->setValue(10);
  check(app.count == 10 && app.values[3], "tracks unlock");
  w.navigate(Settings);
  settle();
  check(w.dirty() && app.count == 10, "preserve edits on navigation");
  auto windowed = w.findChild<QAbstractButton*>("gfx-windowed");
  check(windowed != nullptr, "gfx control");
  windowed->click();
  check(game.ini.text != game.original, "change INI in memory");
  auto hostEdit = w.findChild<QLineEdit*>("serverAddress");
  auto idEdit = w.findChild<QLineEdit*>("keychipId");
  hostEdit->setText("  arcade.example.org  ");
  idEdit->setText("ZX12-ABC12345678");
  auto pending = w.data->pendingIni();
  check(pending.server().address == "arcade.example.org" &&
            pending.server().id == "ZX12-ABC12345678",
        "edited fields");
  auto preview = configDiff(game, pending);
  visibleText(preview);
  check(!preview.contains("ZX12-ABC12345678") &&
            preview.contains("arcade.example.org"),
        "safe preview");
  windowed->click();
  // Capture the editable fields using sample values, never the user's server or
  // serial.
  settle();
  auto screenshot = folder / L"960-2.png";
  check(w.grab().save(QString::fromStdWString(screenshot.wstring())),
        "settings small");
  w.resize(1180, 780);
  settle();
  screenshot = folder / L"1180-2.png";
  check(w.grab().save(QString::fromStdWString(screenshot.wstring())),
        "settings large");
  // Publish previews with sample controls and no local path or catalog footer.
  const QStringList exampleSwitches{"gfx-windowed", "gpio-dipsw2",
                                    "aime-enable"};
  for (auto* button : w.findChildren<QAbstractButton*>()) {
    if (!button->isVisible() || !button->isCheckable() ||
        button->objectName() == "nav")
      continue;
    const QSignalBlocker blocker(button);
    button->setChecked(exampleSwitches.contains(button->objectName()));
  }
  for (auto* spin : w.findChildren<QSpinBox*>()) {
    const QSignalBlocker blocker(spin);
    spin->setValue(0);
  }
  auto footer = w.findChild<QFrame*>("footer");
  check(footer && footer->isVisible(), "locate private footer");
  const QRect publicArea(0, 0, w.width(), footer->mapTo(&w, QPoint(0, 0)).y());
  const auto draft = w.data->pendingIni().text;
  // A theme change must preserve pending edits and the current page.
  for (int index : {1, 2}) {
    mode->setCurrentIndex(index);
    settle();
    check(w.findChild<QLineEdit*>("serverAddress") == hostEdit &&
              w.data->pendingIni().text == draft && w.dirty() &&
              app.count == 10,
          "appearance change lost pending edits");
    check(w.grab(publicArea)
              .save(QString("build/views/settings-%1.png").arg(index)),
          "theme sample");
  }
  mode->setCurrentIndex(0);
  w.data->server = game.ini.server();
  game.ini.text = game.original;
  app.values = app.original;
  app.count = app.oldCount;
  check(!w.dirty(), "reset");
  w.hide();
  std::cout << "Qt Widgets pages and controls OK\n";
}
}  // namespace chu::tests
