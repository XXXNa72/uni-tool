#include "support.h"
#include "ui/widgets.h"
#include <chrono>
#include <QTemporaryDir>
#include <QDir>
#include <iostream>

namespace chu::tests {
void integration(const Path& root) {
  QTemporaryDir preferences(QDir::currentPath() + "/build/appearance-XXXXXX");
  check(preferences.isValid(), "isolated UI preferences");
  Window w(preferences.path().toStdWString());
  w.root = root;

  auto start = std::chrono::steady_clock::now();
  w.refresh();
  w.loading.wait();
  w.finish();
  if (!w.data) fail(w.error.toStdWString());
  auto& d = *w.data;
  auto& g = d.game;
  std::cout << "scan "
            << std::chrono::duration_cast<std::chrono::milliseconds>(
                   std::chrono::steady_clock::now() - start)
                   .count()
            << "ms / songs " << d.catalog.songs.size() << " packs "
            << d.catalog.packs.size() << " screenshots "
            << d.catalog.photos.size() << " skipped " << d.catalog.skipped
            << " overlaps " << d.catalog.merged << "\n";
  check(!d.catalog.songs.empty(), "empty songs");
  for (auto& s : d.catalog.songs)
    if (s.id == 3 && s.title == L"B.B.K.K.B.K.K.") {
      std::cout << "MAS=" << utf8(s.levels[3]) << " ULT=" << utf8(s.levels[4])
                << std::endl;
      check(s.levels[3] == L"12+" && s.levels[4] == L"13+", "chart difficulty");
      check(s.levelText(3, true) == L"12.5" &&
                s.levelText(4, true) == L"13.7" &&
                s.levelText(3, false) == L"12+" && s.constants[5].empty(),
            "chart constants");
    }
  check(!image(d.catalog.songs[0].jacket, true).isNull(), "jacket decoder");
  if (!d.catalog.photos.empty())
    check(!image(d.catalog.photos[0], false).isNull(), "image decoder");
  if (!d.app.valid()) fail(d.app.problem);
  if (!d.daemon.valid()) fail(d.daemon.problem);
  std::cout << "MATE " << g.version << " tracks " << d.app.count << " toggles "
            << d.app.active() + d.daemon.active() << "/10\n";
  check(d.app.valid() && d.daemon.valid(), "mod recognition");
  check(d.app.change(g).data == read(g.bin / appName) &&
            d.daemon.change(g).data == read(g.bin / daemonName),
        "roundtrip original");
  auto changed =
      g.ini.withServer({"music.example.org", "ABCD-01234567890"}, true);
  check(changed.server().ready(), "custom config");
  check(changed.get("chuniio", "path") == g.ini.get("chuniio", "path"),
        "preserve controller");
  render(w, fs::current_path() / L"build" / L"views");
  for (auto& song : d.catalog.songs) {
    if (song.id == 3 && !song.charts[4].empty()) {
      verifyPreview(&w, song, 4, 45000, "build/views/preview");
    }
    if (song.id == 476 && !song.charts[2].empty()) {
      verifyPreview(&w, song, 2, 32000, "build/views/air");
    }
  }
  if (running()) {
    std::cout << "Skipped write tests while game is running\n";
    return;
  }
  Path work =
      fs::current_path() / L"build" / (L"test-" + to_wstring(GetTickCount64()));
  check(fs::create_directory(work), "test root");
  struct Clear {
    Path p;
    ~Clear() {
      std::error_code ec;
      fs::remove_all(p, ec);
    }
  } cleanup{work};
  auto bin = work / L"game" / L"bin";
  fs::create_directories(bin);
  std::map<W, S> hashes;
  for (auto& name : {iniName, appName, daemonName, W(L"project.conf")}) {
    hashes[name] = sha(read(g.bin / name));
    fs::copy_file(g.bin / name, bin / name);
  }
  // Only a sentinel in the isolated copy. Do not open the live timing
  // configuration.
  const W protectedName = L"JudgeTiming.ini";
  const S sentinel = "leave unchanged";
  saveText(bin / protectedName, sentinel);
  runtimeTests(g, work, bin);
  verifyButtons(work, bin, hashes);
  Game sample(bin);
  audioTests(d, sample, work);
  Store store(work / L"local", sample);
  auto protectedHash = sha(read(bin / protectedName));
  rejects(
      [&] {
        store.apply(L"blocked", {{protectedName, protectedHash, Bytes{'x'}}});
      },
      "no direct timing writes");
  check(store.list().empty(), "rejected timing write creates no snapshot");
  Mod m(sample, true), a(sample, false);
  for (auto* mod : {&m, &a}) {
    auto original = read(bin / mod->name);
    for (size_t i = 0; i < mod->values.size(); ++i) {
      mod->values[i] ^= 1;
      auto choice = mod->change(sample);
      check(choice.data != original, "toggle edit");
      for (auto& span : rules(mod->main)[i].spans) {
        auto bytes = mod->values[i] ? span.on : span.off;
        check(std::equal(bytes.begin(), bytes.end(),
                         choice.data.begin() + span.pos),
              "rule state");
        std::copy_n(original.begin() + span.pos, bytes.size(),
                    choice.data.begin() + span.pos);
      }
      check(choice.data == original, "unexpected change");
      mod->values[i] ^= 1;
    }
  }
  m.count = 13;
  rejects([&] { m.change(sample); }, "track bound");
  m.count = 10;
  m.values[3] = 0;
  rejects([&] { m.change(sample); }, "track dependency");
  m.count = m.oldCount == 6 ? 7 : 6;
  for (auto* mod : {&m, &a})
    for (auto& v : mod->values) v ^= 1;
  auto next = sample.ini.withServer({"localhost", "A00E-01B00000001"}, true);
  store.apply(L"测试", {m.change(sample),
                        a.change(sample),
                        {iniName, hashes[iniName],
                         Bytes(next.text.begin(), next.text.end())}});
  Game after(bin);
  Mod m2(after, true), a2(after, false);
  check(m2.valid() && a2.valid() && m2.values == m.values &&
            a2.values == a.values && m2.count == m.count,
        "modified state recognized");
  check(after.ini.server().ready() && after.ini.server().address == "localhost",
        "local address saved to copy");
  rejects([&] { m.change(sample); }, "stale binaries");
  check(store.list().size() == 1, "list backups");
  auto first = store.list().front();
  const auto manifest = first.folder / L"snapshot.txt";
  const auto legacyLine =
      "JudgeTiming.ini " + protectedHash + " " + protectedHash + "\n";
  saveText(manifest, readText(manifest) + legacyLine);
  auto mixed = store.list();
  check(mixed.size() == 1 && mixed.front().skippedLegacyTiming &&
            mixed.front().files.size() == 3,
        "legacy mixed snapshot lists only supported files");
  first = mixed.front();
  auto forbidden = first;
  forbidden.files.push_back({protectedName, protectedHash, protectedHash});
  rejects([&] { store.restore(forbidden); }, "no legacy timing restore");
  store.restore(first);
  for (auto& pair : hashes)
    check(sha(read(bin / pair.first)) == pair.second, "restore mismatch");
  check(store.list().size() == 2, "safety backup");
  store.capture();
  check(store.list().size() == 3, "manual backup");
  for (const auto& item : store.list()) {
    check(!fs::exists(item.folder / (protectedName + L".bak")),
          "no timing file in backups");
    check(std::none_of(
              item.files.begin(), item.files.end(),
              [&](const Item& file) { return file.name == protectedName; }),
          "no timing restore targets");
  }
  check(readText(bin / protectedName) == sentinel,
        "timing sentinel unchanged after save and restore");
  saveText(first.folder / (iniName + L".bak"), "bad");
  rejects([&] { store.restore(first); }, "corrupt backup");
  auto broken = read(bin / daemonName);
  broken[0x24D008] ^= 1;
  fs::remove(bin / daemonName);
  write(bin / daemonName, broken);
  check(!Mod(sample, false).valid(), "partial 6401 patch");
  broken[0x24D008] ^= 1;
  broken[200] ^= 1;
  fs::remove(bin / daemonName);
  write(bin / daemonName, broken);
  check(!Mod(sample, false).valid(), "build mismatch");
  auto stale = Change{iniName, "different", Bytes{'a'}};
  rejects([&] { store.apply(L"测试", {m.change(sample), stale}); },
          "multi-file stale check");
  check(sha(read(bin / appName)) == hashes[appName], "preflight integrity");
  sample.version = "2.51.00";
  check(!Mod(sample, true).valid(), "unsupported version");
  for (auto& pair : hashes)
    check(sha(read(g.bin / pair.first)) == pair.second,
          "live game file unexpectedly changed");
  std::cout << "Copy-only writes and restores OK, live hashes unchanged\n";
}
}  // namespace chu::tests
