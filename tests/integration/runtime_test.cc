#include "support.h"
#include "ui/widgets.h"
#include <QDialog>
#include <QDoubleSpinBox>
#include <QProcess>
#include <cstring>
#include <iostream>
#include <utility>

namespace chu::tests {
void runtimeTests(const Game& live, const Path& work, const Path& bin) {
  using namespace chu::runtime;
  auto originalDb = live.root / L"data" / L"db";
  auto db = bin.parent_path() / L"data" / L"db";
  if (!fs::is_regular_file(originalDb / modules[Play].table) ||
      !fs::is_regular_file(originalDb / modules[Judge].table))
    return;
  fs::create_directories(db);
  std::array<Bytes, TrackCount> originals;
  for (unsigned i = 0; i < TrackCount; ++i) {
    auto& source = originals[i] = read(originalDb / modules[i].table);
    write(db / modules[i].table, source);
    check(source.size() == bytes, "MATE option size");
    Table t{};
    std::memcpy(t.original, source.data(), bytes);
    for (int delta = -maxDeltaTenths; delta <= maxDeltaTenths; ++delta) {
      check(t.decode(delta), "known option table");
      auto once = source;
      check(t.apply(once.data(), 0, bytes) && t.apply(once.data(), 0, bytes),
            "idempotent table load");
      for (int j = 0; j < slots; ++j) {
        double effective = 0;
        std::memcpy(&effective, once.data() + t.positions[j], 8);
        check(effective == (j - 20 + delta) / 10.,
              "per-option runtime offsets");
        if ((j == 40 && delta == 10) || (j == 20 && delta == 30))
          check(effective == 3.0,
                "2.0 + 1.0 and 0.0 + 3.0 must both produce 3.0");
        if ((j == 0 && delta == -10) || (j == 20 && delta == -30))
          check(effective == -3.0, "negative offsets beyond -2.0 must survive");
        std::memcpy(once.data() + t.positions[j],
                    source.data() + t.positions[j], 8);
      }
      check(once == source, "slot names, flags and display labels unchanged");
    }
    check(!t.decode(maxDeltaTenths + 1) && !t.decode(-maxDeltaTenths - 1),
          "reject invalid offset");
    t.original[23] ^= 1;
    check(!t.decode(1), "reject altered original");
  }
  auto local = work / L"runtime-host";
  Window w(local);
  w.root = bin;
  w.setAttribute(Qt::WA_DontShowOnScreen);
  w.refresh();
  w.loading.wait();
  w.finish();
  w.navigate(ModPage);
  w.show();
  settle();
  auto open = w.findChild<QPushButton*>("runtimeSettings");
  check(open, "runtime settings available");
  bool edited = false;
  QTimer::singleShot(80, &w, [&] {
    auto dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
    if (!dlg) return;
    auto enable = dlg->findChild<QAbstractButton*>("enableOffsets");
    auto a = dlg->findChild<QDoubleSpinBox*>(modules[Play].id);
    auto b = dlg->findChild<QDoubleSpinBox*>(modules[Judge].id);
    auto save = dlg->findChild<QPushButton*>("saveOffsets");
    auto reset = dlg->findChild<QPushButton*>("offsetReset");
    if (!enable || !a || !b || !save || !reset || enable->isChecked()) {
      dlg->reject();
      return;
    }
    enable->click();
    if (save->isEnabled()) {
      dlg->reject();
      return;
    }
    a->setValue(-0.2);
    reset->click();
    if (enable->isChecked() || a->value() != 0) {
      dlg->reject();
      return;
    }
    enable->click();
    const auto displays = [dlg](const QString& text) {
      for (auto* label : dlg->findChildren<QLabel*>())
        if (label->text() == text &&
            label->contentsRect().width() >=
                label->fontMetrics().horizontalAdvance(text))
          return true;
      return false;
    };
    a->setValue(10.0);
    b->setValue(-10.0);
    if (!displays("+12.0") || !displays("-12.0")) {
      dlg->reject();
      return;
    }
    a->setValue(3.0);
    b->setValue(-3.0);
    if (!save->isEnabled() || !displays("+3.0") || !displays("-3.0") ||
        !displays("+5.0") || !displays("-5.0")) {
      dlg->reject();
      return;
    }
    edited = dlg->grab().save("build/views/RuntimeOffsets.png");
    save->click();
  });
  open->click();
  settle();
  check(edited && !w.dirty(), "runtime profile saved outside game");
  w.hide();
  Game target(bin);
  mods::Host host;
  host.load(local, target, {}, true);
  auto saved = host.profile();
  check(saved.active() && saved.offsets.delta[Play] == 30 &&
            saved.offsets.delta[Judge] == -30,
        "profile restored");
  {
    std::stop_source cancelled;
    cancelled.request_stop();
    rejects([&] {
      mods::Host::readSnapshot(local, target, true, cancelled.get_token());
    }, "cancelled profile read cannot publish a snapshot");

    const auto flag = local / L"chart-constants.txt";
    saveText(flag, utf8(target.root.wstring()));
    auto snapshot = mods::Host::readSnapshot(local, target, true);
    // Only change the temporary preferences, after the worker's read.
    saveText(flag, "");
    auto disabled = saved;
    disabled.enabled = false;
    host.save(disabled);
    Catalog catalog;
    mods::Host restored;
    rejects([&] { restored.applySnapshot(live, catalog, snapshot); },
            "a snapshot belongs to a single game directory");
    restored.applySnapshot(target, catalog, std::move(snapshot));
    check(restored.profile().active() && restored.constantsEnabled() &&
              restored.problem.empty(),
          "applying a snapshot does not reread the profile or overlay flag");
    host.save(saved);
  }
  const auto probeSource =
      fs::current_path() / L"build" / L"runtime" / L"fixture" / L"bin";
  check(fs::is_regular_file(probeSource / L"OptionProbe.exe") &&
            fs::is_regular_file(probeSource / L"OptionReaderTest.dll"),
        "missing x86 runtime test fixtures");
  {
    for (auto filename : {L"OptionProbe.exe", L"OptionReaderTest.dll"})
      fs::copy_file(probeSource / filename, bin / filename);
    auto probe = bin / L"OptionProbe.exe";
    auto prepared = mods::Host::inspect(target, saved.offsets);
    wcscpy_s(prepared.executable, probe.c_str());
    auto handle = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr,
                                     PAGE_READWRITE, 0, sizeof(Session),
                                     L"Local\\CHUToolBox.UnitTest.Options");
    check(handle && GetLastError() != ERROR_ALREADY_EXISTS,
          "cross test channel");
    auto state = static_cast<Session*>(
        MapViewOfFile(handle, FILE_MAP_WRITE, 0, 0, sizeof(Session)));
    check(state != nullptr, "x64 mapping");
    *state = prepared;
    auto code = QProcess::execute(QString::fromStdWString(probe.wstring()),
                                  QStringList{"cross"});
    bool ok = code == 0 && state->connected == 1 && !state->fault &&
              state->observed[Play] == -1 && state->observed[Judge] == -1 &&
              state->tail[Play] == 511 && state->tail[Judge] == 511;
    UnmapViewOfFile(state);
    CloseHandle(handle);
    check(ok, "x86 round trip with x64 host and copied option tables");
    std::cout << "x64 host and x86 runtime reception OK\n";
  }
  if (fs::exists(live.bin / L"start.bat")) {
    const auto original = read(live.bin / L"start.bat");
    if (sha(original) ==
        "f0f26e6a1e22712e09ffee516fc84387b8ed53a37b9dc4e3a03ae02e46f12c9e") {
      auto launcher = bin / L"start.bat";
      write(launcher, original);
      auto plan = host.prepare(target, launcher);
      auto text = readText(plan.script);
      check(plan.script.parent_path().parent_path() == local / L"runtime" &&
                fs::is_regular_file(plan.script.parent_path() /
                                    L"CHURuntime.dll") &&
                text.find("CHURuntime.dll") != S::npos &&
                text.find(utf8(bin)) != S::npos &&
                plan.prepared.options.delta[Play] == 30 &&
                read(launcher) == original,
            "prepare session without launch");
      check(host.prepare(target, launcher).script == plan.script,
            "re-validate cached launch");
      saveText(launcher, "@echo off\r\n");
      rejects([&] { host.prepare(target, launcher); },
              "unknown launch script blocked");
    }
  }
  host.load(local, live, {}, true);
  check(!host.profile().active(), "per-game settings isolated");
  host.load(local, target, {}, true);
  saved.enabled = false;
  host.save(saved);
  host.load(local, target, {}, true);
  check(!host.profile().active() && host.profile().offsets.delta[Play] == 30,
        "disabled retains settings");
  for (const auto& item : fs::directory_iterator(local / L"mods")) {
    saveText(item.path(),
             R"({"version":1,"enabled":true,"playTimingOffset":30})");
    host.load(local, target, {}, true);
    check(!host.profile().active() && !host.problem.empty(),
          "missing value must not become +9.9");
  }
  for (unsigned i = 0; i < TrackCount; ++i)
    check(read(db / modules[i].table) == originals[i] &&
              read(originalDb / modules[i].table) == originals[i],
          "no option table writes");
  std::cout
      << "Runtime settings, " << TrackCount * slots * (2 * maxDeltaTenths + 1)
      << " combinations including +/-3.0, original tables and launcher OK\n";
}
}  // namespace chu::tests
