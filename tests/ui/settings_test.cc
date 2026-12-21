#include "support.h"
#include "ui/widgets.h"
#include <iostream>

namespace chu::tests {
// Exercise the same confirmation dialogs and signals as the desktop build, on a
// sandbox copy.
static void clickAndAccept(Window& w, const QString& action) {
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
  check(w.loading.valid(), "refresh missing after confirmed operation");
  w.loading.wait();
  w.finish();
  settle();
  check(w.data != nullptr, "reload after save");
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
