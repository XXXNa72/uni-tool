#include "support.h"
#include "ui/task_dialog.h"
#include "ui/widgets.h"
#include <QDir>
#include <QEventLoop>
#include <QScrollBar>
#include <QDialog>
#include <QListView>
#include <QPointer>
#include <QTemporaryDir>
#include <QTimer>
#include <iostream>
#include <thread>

namespace chu::tests {
void galleryTests() {
  QTemporaryDir scratch(QDir::currentPath() + "/build/gallery-XXXXXX");
  check(scratch.isValid(), "isolated capture preferences");
  const Path base = scratch.path().toStdWString();
  const Path a = base / L"first", b = base / L"second";
  const S original = "[packinfo]\nversion=2.50.00\n";
  for (const auto& root : {a, b}) saveText(root / L"bin" / iniName, original);
  Window w(base / L"local");
  w.setAttribute(Qt::WA_DontShowOnScreen);
  auto load = [&](const Path& root) {
    w.root = root;
    w.refresh();
    w.loading.wait();
    w.finish();
    check(w.data != nullptr, "load game for screenshot preferences");
    w.navigate(Gallery);
  };
  auto toggle = [&] {
    settle();
    auto button = w.findChild<QAbstractButton*>("autoResultCapture");
    check(button != nullptr, "capture switch available in an empty gallery");
    return button;
  };
  load(a);
  check(!toggle()->isChecked() && !fs::exists(w.data->game.screens),
        "capture defaults off and does not create a folder on scan");
  toggle()->click();
  check(toggle()->isChecked() && !w.dirty() &&
            fs::is_directory(w.data->game.screens),
        "enable capture independently of game or mod settings");
  load(b);
  check(!toggle()->isChecked(), "do not capture a different installation");
  load(a);
  check(toggle()->isChecked(), "capture preference restored on reload");
  toggle()->click();
  load(a);
  check(!toggle()->isChecked() && readText(a / L"bin" / iniName) == original &&
            fs::is_empty(w.data->game.screens),
        "capture stays off and leaves game settings untouched");
}

void songLevelTests() {
  QTemporaryDir scratch(QDir::currentPath() + "/build/levels-XXXXXX");
  check(scratch.isValid(), "isolated song filters");
  const Path root = scratch.path().toStdWString();
  saveText(root / L"bin" / iniName, "[packinfo]\nversion=2.50.00\n");
  Window w(root);
  w.data = std::make_unique<Data>(root);
  auto& cat = w.data->catalog;
  cat.genres = {L"Pop", L"Jazz"};
  cat.packs = {{L"Base"}, {L"Extra"}};
  auto add = [&](int id, W title, W genre, W pack, std::array<W, 6> levels) {
    auto& song = cat.songs.emplace_back();
    song.id = id;
    song.title = title;
    song.genre = genre;
    song.pack = pack;
    song.keywords = title + L" " + to_wstring(id);
    song.levels = levels;
  };
  add(13, L"echo", L"Pop", L"Base", {L"9", L"13+"});
  add(20, L"echo", L"Pop", L"Base", {L"10", L"13", L"13"});
  add(21, L"echo", L"Pop", L"Extra", {L"", L"", L"13", L"14+"});
  add(22, L"echo", L"Jazz", L"Base", {L"", L"", L"", L"13", L"", L"WE"});
  add(23, L"wave13", L"Pop", L"Base", {L"13"});

  w.navigate(Music);
  auto level = w.findChild<QComboBox*>("songLevel");
  auto search = w.findChild<QLineEdit*>("search");
  check(level && search && level->currentIndex() == 0, "song filter controls");
  QStringList choices;
  for (int i = 0; i < level->count(); ++i) choices << level->itemText(i);
  check(choices == QStringList{"所有等级", "9", "10", "13", "13+", "14+", "WE"},
        "unique levels in numeric order");
  search->setText("13");
  check(w.filtered == std::vector<int>{0, 4}, "numbers search IDs and titles");
  search->setText("lV13");
  check(level->currentText() == "13" && w.filtered == std::vector<int>{1, 2, 3, 4},
        "exact level shortcut");
  search->setText("13+");
  check(level->currentText() == "13+" && w.filtered == std::vector<int>{0},
        "plus level shortcut");
  search->clear();
  check(level->currentIndex() == 0 && w.filtered.size() == cat.songs.size(),
        "clear shortcut resets level selection");
  search->setText("Lv17");
  check(w.filtered.empty(), "no songs with requested level");
  search->setText("LvWE");
  check(level->currentText() == "WE" && w.filtered == std::vector<int>{3},
        "special level");
  level->setCurrentText("13");
  check(search->text().isEmpty() && w.filtered == std::vector<int>{1, 2, 3, 4},
        "changing the level replaces shortcut with one row per matching song");
  search->setText("echo");
  for (auto box : w.findChildren<QComboBox*>()) {
    if (box->findText("Pop") >= 0) box->setCurrentText("Pop");
    if (box->findText("Base") >= 0) box->setCurrentText("Base");
  }
  check(w.filtered == std::vector<int>{1}, "combine all song filters");
  w.navigate(Packages);
  w.navigate(Music);
  settle();
  level = w.findChild<QComboBox*>("songLevel");
  check(level && level->currentText() == "13" &&
            w.filtered == std::vector<int>{1},
        "preserve song filters on navigation");
  level->setCurrentIndex(0);
  check(w.filtered == std::vector<int>{0, 1}, "reset only the level filter");
}

static void waitForResources(Window& w) {
  auto packs = w.findChild<QComboBox*>("resourcePack");
  check(packs != nullptr, "resource pack selector exists");
  if (!packs->isEnabled()) {
    struct EnabledLoop final : QEventLoop {
      bool eventFilter(QObject*, QEvent* event) override {
        if (event->type() == QEvent::EnabledChange) quit();
        return false;
      }
    } waiting;
    packs->installEventFilter(&waiting);
    QTimer::singleShot(120000, &waiting, &QEventLoop::quit);
    waiting.exec();
  }
  check(packs->isEnabled() && packs->count() > 0,
        "resource scan completed");
}

void taskPageTests() {
  QTemporaryDir scratch(QDir::currentPath() + "/build/task-pages-XXXXXX");
  check(scratch.isValid(), "isolated task pages");
  const Path root = scratch.path().toStdWString();
  saveText(root / L"bin" / iniName, "[packinfo]\nversion=2.50.00\n");
  Window w(root);
  w.setAttribute(Qt::WA_DontShowOnScreen);
  w.data = std::make_unique<Data>(root);
  w.navigate(Resources);
  QPointer<QPushButton> scan = w.findChild<QPushButton*>("resourceRescan");
  auto packs = w.findChild<QComboBox*>("resourcePack");
  auto apply = w.findChild<QPushButton*>("resourceApply");
  check(scan && packs && apply && scan->text() == "取消扫描",
        "scan offers cancellation");
  scan->click();
  settle();
  check(scan->text() == "重新扫描" && !packs->isEnabled() && !apply->isEnabled(),
        "cancelled results cannot enable resource changes");
  scan->click();
  waitForResources(w);
  scan->click();
  w.navigate(Home);
  settle();
  check(!scan, "a pending scan does not retain a discarded page");

  bool protectedWrite = false, background = false;
  const auto mainThread = std::this_thread::get_id();
  ui::runBatch(&w, "测试", [&](Store::Progress progress) {
    background = std::this_thread::get_id() != mainThread;
    QMetaObject::invokeMethod(&w, [&] {
      if (auto dialog = w.findChild<QDialog*>()) {
        dialog->reject();
        protectedWrite = dialog->isVisible();
      }
    }, Qt::QueuedConnection);
    progress(1, 1);
  });
  check(background && protectedWrite, "batch writes ignore dialog rejection");
  rejects([&] {
    ui::runBatch(&w, "测试", [](Store::Progress) { fail(L"batch error"); });
  }, "batch exceptions reach the caller after the dialog closes");
}

static void selectResources(Window& w) {
  waitForResources(w);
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
