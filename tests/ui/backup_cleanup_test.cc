#include "support.h"
#include "ui/widgets.h"
#include <QCheckBox>
#include <QDir>
#include <QTemporaryDir>

namespace chu::tests {
void backupCleanupTests() {
  QTemporaryDir scratch(QDir::currentPath() + "/build/cleanup-XXXXXX");
  check(scratch.isValid(), "isolated backup cleanup");
  const Path base = scratch.path().toStdWString();
  const S config = "[packinfo]\nversion=2.50.00\n";
  for (auto name : {L"first", L"other"})
    saveText(base / name / L"bin" / iniName, config);
  Window w(base / L"local");
  w.setAttribute(Qt::WA_DontShowOnScreen);
  w.root = base / L"first";
  w.data = std::make_unique<Data>(w.root);
  const Game other(base / L"other");
  const Store store(w.local, w.data->game), foreign(w.local, other);
  const Path bak = iniName + L".bak";
  auto snapshot = [&](const Game& game, const W& id, bool legacy = false) {
    const S time = "2026-12-22  11-12-33";
    const Path dir = store.folder / (wide(time) + L"_" + id);
    saveText(dir / bak, config);
    const S hash = sha(read(dir / bak));
    const S hashes = " " + hash + " " + hash + "\n";
    saveText(dir / L"snapshot.txt",
             "CHU1\n" + utf8(game.root) + "\n" + game.version +
                 "\n保存更改\n" + time + "\n" + utf8(iniName) + hashes +
                 (legacy ? "JudgeTiming.ini" + hashes : ""));
  };
  snapshot(w.data->game, L"52509E1F");
  snapshot(w.data->game, L"52509E1E");
  snapshot(w.data->game, L"52509E1D", true);
  snapshot(other, L"52509E1C");
  const auto all = store.list();
  check(all.size() == 3 && all[0].cleanupBytes && all[1].cleanupBytes &&
            all[2].skippedLegacyTiming && !all[2].cleanupBytes,
        "only complete backups of this installation are selectable");
  const auto& a = all[0];
  const auto& b = all[1];
  const Path manifest = b.folder / L"snapshot.txt";
  check(*b.cleanupBytes == fs::file_size(manifest) + config.size(),
        "backup size includes the manifest");

  w.navigate(History);
  w.show();
  settle();
  QPushButton* cleanup = nullptr;
  for (auto* button : w.findChildren<QPushButton*>())
    if (button->text() == "清理备份") cleanup = button;
  check(cleanup && !cleanup->isEnabled(), "nothing selected by default");
  for (auto* box : w.findChildren<QCheckBox*>("backupSelection"))
    if (box->isEnabled()) box->click();
  check(cleanup->isEnabled(), "enable cleanup after selection");
  bool cancelled = false;
  QTimer respond;
  QObject::connect(&respond, &QTimer::timeout, &respond, [&] {
    auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
    if (!box) return;
    cancelled = box->defaultButton() &&
                box->buttonRole(box->defaultButton()) == QMessageBox::RejectRole;
    box->reject();
  });
  respond.start(25);
  cleanup->click();
  respond.stop();
  check(cancelled && store.list().size() == 3, "cancel preserves backups");

  std::vector<Path> calls;
  auto recycle = [&](const Path& p) {
    calls.push_back(p);
    return p == b.folder;
  };
  rejects([&] { store.recycle({a, a}, recycle); }, "duplicate selection");
  const auto otherGame = foreign.list();
  check(otherGame.size() == 1, "separate game fixture");
  rejects([&] { store.recycle(otherGame, recycle); }, "other game");
  const S original = readText(manifest);
  saveText(manifest, original + "\n");
  rejects([&] { store.recycle({a, b}, recycle); }, "changed manifest");
  saveText(manifest, original);
  saveText(b.folder / bak, S(config.size(), 'x'));
  rejects([&] { store.recycle({a, b}, recycle); }, "changed backup contents");
  saveText(b.folder / bak, config);
  check(calls.empty(), "preflight the entire selection before any moves");
  check(store.recycle({b, a}, recycle) == 1 &&
            calls == std::vector<Path>{b.folder, a.folder},
        "report partial success in selection order");
  calls.clear();
  saveText(b.folder / L"notes.txt", "keep");
  rejects([&] { store.recycle({a, b}, recycle); }, "unexpected user file");
  const auto changed = store.list();
  check(calls.empty() && changed.size() == 3 && !changed[1].cleanupBytes,
        "protect backups containing extra files");
}
}  // namespace chu::tests
