#include "support.h"
#include "ui/widgets.h"
#include <QDialog>
#include <iostream>

namespace chu::tests {
void musicKeyTests() {
  for (auto key :
       {L"../A000_music0003.acb", L"A000_music../3.acb", L"A000_music00003.acb",
        L"A000_music0003.awb", L"A000_music0003.acb:stream"})
    check(!isMusicKey(key), "invalid music path");
  rejects([] { MusicCue(L"A000_music0003.acb", Bytes(128, 0)); },
          "unknown audio bank");
}

void audioTests(const Data& live, const Game& copy, const Path& work) {
  auto it = std::find_if(
      live.catalog.songs.begin(), live.catalog.songs.end(),
      [](const Song& song) { return song.id == 3 && song.cueId == 3; });
  if (it == live.catalog.songs.end()) return;
  const auto cue = findMusicCue(live.game, live.catalog, *it);
  if (cue.key != L"A000_music0003.acb") return;
  // Corrupt only in-memory copies of a valid @UTF bank. Offsets in the
  // header are big-endian and relative to byte 8.
  auto malformed = cue.source;
  std::fill_n(malformed.begin() + 16, 4, 0xff);
  rejects([&] { MusicCue(cue.key, malformed); }, "ACB string pool beyond file");
  malformed = cue.source;
  std::fill_n(malformed.begin() + 33, 4, 0xff);
  rejects([&] { MusicCue(cue.key, malformed); }, "ACB column outside pool");
  malformed = cue.source;
  auto offset = [&](size_t pos) {
    size_t n = 0;
    for (size_t i = 0; i < 4; ++i) n = (n << 8) | malformed.at(pos + i);
    return 8 + n;
  };
  std::fill(malformed.begin() + offset(12), malformed.begin() + offset(16), 'x');
  rejects([&] { MusicCue(cue.key, malformed); }, "unterminated ACB names");
  const auto src = musicPath(live.game, cue.key),
             dst = musicPath(copy, cue.key);
  fs::create_directories(dst.parent_path());
  for (auto file : {L"CueFile.xml", L"music0003.acb", L"music0003.awb"})
    fs::copy_file(src.parent_path() / file, dst.parent_path() / file);
  const auto awb = dst.parent_path() / L"music0003.awb";
  const auto wave = sha(read(awb));
  Store store(work / L"cue-test", copy);
  int delay = cue.offsetMs == 240 ? 320 : 240;
  store.apply(L"delay", {cue.change(delay)});
  auto delayed = MusicCue(cue.key, read(dst));
  auto snapshot = store.list().at(0);
  check(delayed.offsetMs == delay && delayed.durationMs == cue.durationMs,
        "positive wait");
  rejects([&] { store.apply(L"stale", {cue.change(45)}); },
          "reject stale audio");
  store.apply(L"trim", {delayed.change(-100)});
  auto trimmed = MusicCue(cue.key, read(dst));
  check(trimmed.offsetMs == -100 && trimmed.durationMs == cue.durationMs,
        "negative playback start, absolute not cumulative");
  // Check the emitted command stream independently of the parser's round trip.
  const auto hasCommand = [](const Bytes& bytes, const Bytes& command) {
    return std::search(bytes.begin(), bytes.end(), command.begin(),
                       command.end()) != bytes.end();
  };
  check(hasCommand(delayed.source, {7,
                                    0xd1,
                                    4,
                                    0,
                                    0,
                                    uint8_t(delay >> 8),
                                    uint8_t(delay),
                                    7,
                                    0xd0,
                                    4,
                                    0,
                                    2,
                                    0,
                                    0,
                                    0,
                                    0,
                                    0,
                                    3,
                                    0xe7,
                                    4}),
        "music wait in milliseconds followed by note-on, end and preview");
  check(hasCommand(trimmed.source, {3, 0xe7, 4, 0, 0, 0, 100, 7, 0xd0, 4,
                                    0, 2,    0, 0, 0, 0, 0,   3, 0xe7, 4}),
        "music seek in milliseconds followed by note-on, end and preview");
  check(trimmed.change(cue.offsetMs).data == cue.source,
        "audio byte-exact reset");
  rejects([&] { trimmed.change(-cue.durationMs); }, "cannot trim entire song");
  auto invalid = trimmed.change(100);
  invalid.data.back() ^= 1;
  rejects([&] { store.apply(L"extra", {invalid}); },
          "reject unrelated ACB changes");
  store.restore(snapshot);
  check(read(dst) == cue.source && sha(read(awb)) == wave &&
            read(src) == cue.source,
        "ACB restore; AWB and live data unchanged");
  auto dir = copy.base / L"music" / L"music0003";
  fs::create_directories(dir);
  fs::copy_file(it->folder / L"Music.xml", dir / L"Music.xml");
  if (!it->jacket.empty())
    fs::copy_file(it->jacket, dir / it->jacket.filename());
  Window w(work / L"cue-ui");
  w.root = copy.root;
  w.setAttribute(Qt::WA_DontShowOnScreen);
  w.refresh();
  w.loading.wait();
  w.finish();
  check(w.data && w.data->catalog.songs.size() == 1, "audio UI on test copy");
  w.navigate(Music);
  w.show();
  settle();
  auto table = w.findChild<QTableWidget*>();
  check(table != nullptr, "select song for audio");
  table->setCurrentCell(0, 1);
  auto buttons = w.findChildren<QPushButton*>();
  auto open = std::find_if(buttons.begin(), buttons.end(), [](auto b) {
    return b->isVisible() && b->text() == "单曲音频";
  });
  check(open != buttons.end() && (*open)->isEnabled(), "open audio editor");
  bool edited = false, confirmed = false;
  QTimer timer;
  QObject::connect(&timer, &QTimer::timeout, &timer, [&] {
    auto dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
    if (!dialog) return;
    if (auto msg = qobject_cast<QMessageBox*>(dialog)) {
      for (auto button : msg->buttons())
        if (msg->buttonRole(button) == QMessageBox::AcceptRole) {
          confirmed = true;
          button->click();
          return;
        }
      msg->reject();
      return;
    }
    auto input = dialog->findChild<QSpinBox*>("audioOffsetMs");
    if (input && !edited) {
      auto editor = input->findChild<QLineEdit*>();
      if (!editor) {
        dialog->reject();
        return;
      }
      editor->selectAll();
      editor->insert(QString::number(delay));
      edited = dialog->grab().save("build/views/AudioOffset.png");
      for (auto btn : dialog->findChildren<QPushButton*>())
        if (btn->text() == "保存音频偏移") {
          QTimer::singleShot(0, btn, &QPushButton::click);
          return;
        }
    }
    dialog->reject();
  });
  timer.start(100);
  (*open)->click();
  timer.stop();
  check(edited && confirmed && MusicCue(cue.key, read(dst)).offsetMs == delay,
        "save audio via UI");
  store.restore(snapshot);
  check(read(dst) == cue.source && sha(read(awb)) == wave,
        "audio unchanged after UI restore");
  w.hide();
  std::cout << "ACB offset, preview isolation and rollback OK\n";
}
}  // namespace chu::tests
