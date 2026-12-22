#include "support.h"
#include "ui/widgets.h"
#include <QDir>
#include <QListWidget>
#include <QTemporaryDir>
#include <iostream>

namespace chu::tests {
// Exercise the same confirmation dialogs and signals as the desktop build, on a
// sandbox copy.
static void clickAndAccept(Window& w, const QString& action, bool reload = true) {
  settle();
  auto buttons = w.findChildren<QPushButton*>();
  auto i = std::find_if(buttons.begin(), buttons.end(), [&](auto b) {
    return b->isVisible() && b->text() == action;
  });
  check(i != buttons.end(), "action missing");
  bool accepted = false;
  QTimer respond;
  respond.setInterval(35);
  QObject::connect(&respond, &QTimer::timeout, &respond, [&] {
    auto* modal = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
    if (!modal) return;
    for (auto* b : modal->buttons()) {
      if (modal->buttonRole(b) == QMessageBox::AcceptRole) {
        b->click();
        accepted = true;
        return;
      }
    }
    modal->reject();
  });
  respond.start();
  (*i)->click();
  respond.stop();
  check(accepted, "missing confirm dialog");
  if (!reload) return;
  check(w.loading.valid(), "refresh missing after confirmed operation");
  w.loading.wait();
  w.finish();
  settle();
  check(w.data != nullptr, "reload after save");
}

void driverPickerTests() {
  QTemporaryDir scratch(QDir::currentPath() + "/build/drivers-XXXXXX");
  check(scratch.isValid(), "isolated driver picker");
  const Path root = scratch.path().toStdWString(), bin = root / L"bin";
  const S original =
      "[chuniio]\r\npath = old.dll ; keep\r\n[led]\r\nenable = 1\r\n";
  saveText(bin / iniName, original);
  saveText(bin / L"old.dll", "old fixture");
  saveText(bin / L"other.dll", "new fixture");
  Window w(root / L"local");
  w.setAttribute(Qt::WA_DontShowOnScreen);
  w.root = root;
  w.data = std::make_unique<Data>(root);
  w.navigate(Settings);
  w.show();
  auto pick = [&](const QString& value, bool accept = true) {
    settle();
    auto choose = w.findChild<QPushButton*>("chooseDriver");
    check(choose && choose->isEnabled(), "driver selection available");
    const auto saved =
        QString::fromStdString(w.data->game.ini.get("chuniio", "path"));
    bool selected = false, missingRejected = false;
    QTimer respond;
    QObject::connect(&respond, &QTimer::timeout, &respond, [&] {
      auto dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
      if (!dlg) return;
      auto list = dlg->findChild<QListWidget*>("driverList");
      auto ok = dlg->findChild<QPushButton*>("confirmDriver");
      if (selected || dlg->objectName() != "driverPicker" || !list || !ok ||
          !list->currentItem() ||
          list->currentItem()->data(Qt::UserRole).toString() != saved)
        return dlg->reject();
      // Stand in for browsing to a file without opening a native file dialog.
      auto missing = new QListWidgetItem("missing.dll", list);
      missing->setData(Qt::UserRole, "missing.dll");
      list->setCurrentItem(missing);
      missingRejected = !ok->isEnabled();
      auto item = new QListWidgetItem(value, list);
      item->setData(Qt::UserRole, value);
      list->setCurrentItem(item);
      selected = true;
      if (accept)
        ok->click();
      else
        dlg->reject();
    });
    respond.start(25);
    choose->click();
    check(selected, "driver picker preselects saved driver");
    check(missingRejected, "missing driver cannot be selected");
  };
  pick("other.dll", false);
  check(!w.dirty() && readText(bin / iniName) == original,
        "cancel driver choice");
  pick("other.dll");
  const auto draft = w.data->pendingIni();
  auto summary = configDiff(w.data->game, draft);
  check(w.dirty() && w.data->game.original == original &&
            readText(bin / iniName) == original &&
            draft.text ==
                "[chuniio]\r\npath = other.dll ; keep\r\n[led]\r\nenable = 1\r\n",
        "only driver path changes in draft");
  check(summary.contains("old.dll") && summary.contains("other.dll"),
        "preview both driver paths");
  clickAndAccept(w, "放弃更改", false);
  check(!w.dirty() && w.data->pendingIni().text == original &&
            readText(bin / iniName) == original,
        "discard driver draft");
  if (!running()) {
    pick("other.dll");
    clickAndAccept(w, "保存更改");
    check(!w.dirty() && readText(bin / iniName) == draft.text,
          "save and reload controller choice");
    auto backups = Store(w.local, w.data->game).list();
    check(backups.size() == 1 && backups.front().files.size() == 1 &&
              backups.front().files.front().name == iniName,
          "only back up controller configuration");
    w.navigate(History);
    clickAndAccept(w, "恢复");
    check(readText(bin / iniName) == original &&
              readText(bin / L"other.dll") == "new fixture",
          "restoring the driver setting leaves the file untouched");
  }

  if (running()) return;
  const auto source = root / L"vendor" / L"io.dll";
  const auto external = QString::fromStdWString(source.wstring());
  const S clean = "[led]\r\nenable = 1\r\n";
  saveText(source, "vendor driver");
  for (bool collision : {false, true}) {
    w.root = root / (collision ? L"conflict" : L"fresh");
    const auto target = w.root / L"bin", config = target / iniName;
    const S name = collision ? "io-2.dll" : "io.dll";
    const auto copy = target / wide(name);
    saveText(config, clean);
    if (collision) saveText(target / L"io.dll", "existing driver");
    w.data = std::make_unique<Data>(w.root);
    w.navigate(Settings);
    pick(external, false);
    check(!w.dirty() && !fs::exists(copy) && readText(config) == clean,
          "cancel external driver import");
    pick(external);
    check(w.dirty() && w.data->pendingIni().get("chuniio", "path") == name &&
              !fs::exists(copy) && readText(config) == clean,
          "import stages a local filename without copying the driver");
    clickAndAccept(w, "放弃更改", false);
    check(!w.dirty() && w.data->pendingIni().text == clean && !fs::exists(copy),
          "discard removes the pending driver and leaves no empty section");
    if (running()) return;
    pick(external);
    clickAndAccept(w, "保存更改");
    check(w.data->game.ini.get("chuniio", "path") == name &&
              readText(copy) == "vendor driver" &&
              readText(source) == "vendor driver",
          "save copies the driver next to the INI and keeps the source");
    const auto same = planDriver(w.data->game, source);
    check(!same.copy && same.name == wide(name) &&
              ui::driverStatus(w.data->game).ready,
          "reuse an existing identical driver");
    if (collision)
      check(readText(target / L"io.dll") == "existing driver",
            "same-name import preserves the existing driver");
    w.navigate(History);
    clickAndAccept(w, "恢复");
    check(readText(config) == clean,
          "restore configuration without driver section");
  }

  auto& game = w.data->game;
  const auto another = root / L"vendor" / L"pad.dll";
  saveText(another, "second driver");
  auto plan = planDriver(game, another);
  auto next = game.ini;
  next.set("chuniio", "path", "pad.dll");
  const Change edit{iniName, sha(read(game.bin / iniName)),
                    Bytes(next.text.begin(), next.text.end())};
  Store store(w.local, game);
  bool copied = false;
  rejects([&] {
    store.apply(L"模拟保存失败", {edit}, false,
                [&](size_t done, size_t total) {
                  if (done == total) {
                    copied = fs::exists(game.bin / plan.name);
                    fail(L"取消保存");
                  }
                },
                &plan);
  }, "driver transaction must roll back");
  check(copied && !fs::exists(game.bin / plan.name) &&
            readText(game.bin / iniName) == clean,
        "failed save restores configuration and removes only the new copy");
  saveText(another, "changed after preview");
  rejects([&] { store.apply(L"驱动已变化", {edit}, false, {}, &plan); },
          "reject driver replaced after preview");
  check(!fs::exists(game.bin / plan.name) && readText(game.bin / iniName) == clean,
        "a replaced source is never installed");
}

void verifyButtons(const Path& work, const Path& bin,
                   const std::map<W, S>& hashes) {
  auto local = work / L"test-ui";
  Window w(local);
  w.root = bin;
  w.setAttribute(Qt::WA_DontShowOnScreen);
  w.refresh();
  w.loading.wait();
  w.finish();
  w.show();
  settle();
  check(w.data && w.data->game.bin == bin, "UI uses copied binaries");
  auto original = w.data->game.ini;
  w.navigate(ModPage);
  settle();
  auto exact = w.findChild<QAbstractButton*>("chartConstants");
  check(exact && !exact->isChecked(), "constant mod off by default");
  exact->click();
  check(exact->isChecked() && !w.dirty() &&
            readText(local / L"chart-constants.txt") ==
                utf8(w.data->game.root.wstring()),
        "persist constants locally");
  w.refresh();
  w.loading.wait();
  w.finish();
  settle();
  exact = w.findChild<QAbstractButton*>("chartConstants");
  check(exact && exact->isChecked() && !w.dirty(),
        "restore constant preference after refresh");
  exact->click();
  check(!exact->isChecked() && !w.dirty() &&
            readText(local / L"chart-constants.txt").empty(),
        "disable constant display");
  for (auto& item : hashes)
    check(sha(read(bin / item.first)) == item.second,
          "constant toggle did not modify game files");
  auto change = w.findChild<QAbstractButton*>("app0");
  auto tracks = w.findChild<QSpinBox*>("tracks");
  check(change && tracks, "mod inputs");
  check(!w.findChild<QWidget*>("judgeA") && !w.findChild<QWidget*>("judgeB"),
        "no legacy timing controls on mod page");
  const int desired = tracks->value() == 6 ? 7 : 6;
  change->click();
  tracks->setValue(desired);
  w.navigate(Settings);
  settle();
  const ServerSettings edited{"192.0.2.42", "ZX12-00000000001"};
  auto hostEdit = w.findChild<QLineEdit*>("serverAddress");
  auto idEdit = w.findChild<QLineEdit*>("keychipId");
  check(hostEdit && idEdit, "missing server inputs");
  hostEdit->setText("https://invalid.example.org/");
  idEdit->clear();
  auto save = w.findChild<QPushButton*>("primary");
  check(save && save->text() == "保存更改", "save button");
  save->click();
  check(!w.loading.valid() && w.dirty() &&
            sha(read(bin / iniName)) == hashes.at(iniName),
        "reject invalid draft");
  hostEdit->setText(QString::fromStdString(edited.address));
  idEdit->setText(QString::fromStdString(edited.id));
  // Appearance and game settings have independent save paths.
  const auto themeFile = local / L"theme.txt";
  auto mode = w.findChild<QComboBox*>("themeMode");
  check(mode && !fs::exists(themeFile), "fresh appearance preferences");
  const auto snapshot = [&] {
    std::map<Path, S> files;
    for (const auto& entry : fs::recursive_directory_iterator(local)) {
      if (entry.is_regular_file() && entry.path() != themeFile)
        files.emplace(entry.path(), sha(read(entry.path())));
    }
    return files;
  };
  const auto before = snapshot();
  for (const auto* choice : {"light", "dark", "system"}) {
    mode->setCurrentIndex(mode->findData(QString::fromLatin1(choice)));
    settle();
    check(readText(themeFile) == choice && snapshot() == before,
          "switching appearance writes only the theme preference");
    check(w.dirty() && w.data->pendingIni().server() == edited &&
              w.data->app.count == desired && !w.loading.valid(),
          "appearance switch keeps cabinet and mod edits in memory");
    for (const auto& [name, hash] : hashes)
      check(sha(read(bin / name)) == hash, "appearance changed a game file");
  }
  const auto themeTime = fs::last_write_time(themeFile);
  auto toggle = w.findChild<QAbstractButton*>("syncAime");
  if (!original.get("dns", "aimeDB").empty()) {
    check(toggle && toggle->isChecked(), "default AimeDB follow option");
    toggle->click();
    check(w.data->pendingIni().get("dns", "aimeDB") ==
              original.get("dns", "aimeDB"),
          "opt out AimeDB");
    toggle->click();
  }
  w.navigate(Home);
  settle();
  w.navigate(Settings);
  settle();
  check(w.dirty() && w.data->pendingIni().server() == edited,
        "server draft survived navigation");
  check(w.findChild<QLineEdit*>("keychipId")->echoMode() == QLineEdit::Password,
        "hidden on return");
  check(sha(read(bin / iniName)) == hashes.at(iniName),
        "no INI writes before save");
  clickAndAccept(w, "保存更改");
  check(readText(themeFile) == "system" &&
            fs::last_write_time(themeFile) == themeTime,
        "saving game settings must not write appearance preferences");
  auto& current = w.data->game.ini;
  check(w.data->app.count == desired && current.server().ready() &&
            current.server() == edited && !w.dirty(),
        "saved via UI");
  check(current.get("chuniio", "path") == original.get("chuniio", "path"),
        "controller path changed");
  check(current.get("packinfo", "pack") == original.get("packinfo", "pack"),
        "pack field changed");
  auto expected = original.withServer(edited, true);
  checkLaunchSettings(current, Game(bin).ini);
  check(current.text == expected.text, "unexpected INI edit");
  w.navigate(History);
  clickAndAccept(w, "恢复");
  for (auto& [name, hash] : hashes)
    check(sha(read(bin / name)) == hash, "Qt restore mismatch");
  check(Store(local, w.data->game).list().size() == 2,
        "independent automatic backups");
  w.hide();
  std::cout
      << "Qt save, custom server, controller preservation and restore OK\n";
}
}  // namespace chu::tests
