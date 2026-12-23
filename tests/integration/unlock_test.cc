#include "core/core.h"
#include "features/unlock/unlock.h"
#include <iostream>

namespace chu {
namespace {
void requireResource(bool ok, const char* message) {
  if (!ok) throw std::runtime_error(message);
}
template <class F>
void mustReject(F fn, const char* message) {
  try {
    fn();
  } catch (const std::exception&) {
    return;
  }
  throw std::runtime_error(message);
}

// Keep the expected tags and values independent of the implementation's rule
// table.
S xml(const S& type, bool open) {
  const S tag = type == "Music"   ? "firstLock"
                : type == "Event" ? "alwaysOpen"
                                  : "defaultHave";
  const S value = (type == "Music") != open ? "true" : "false";
  return "\xef\xbb\xbf<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n<" + type +
         "Data>\r\n"
         "  <!-- <" +
         tag + ">false</" + tag +
         "> -->\r\n"
         "  <name><str>テスト &amp; 测试</str><" +
         tag + ">true</" + tag +
         "></name>\r\n"
         "  <" +
         tag + "> " + value + " </" + tag + ">\r\n</" + type + "Data>\r\n";
}
}  // namespace

void testResources(const Path& work) {
  const auto root = work / L"resources" / L"game";
  const auto ini = root / L"bin" / iniName;
  const S config = "[packinfo]\r\nversion=2.50.00\r\n[vfs]\r\noption=extra\r\n";
  saveText(ini, config);
  Game game(root);
  Store store(work / L"resources" / L"local", game);
  std::map<Path, S> original, opened;
  auto add = [&](const Path& pack, const W& type, const W& id,
                 bool open = false) {
    W dir = lower(type.substr(0, 1)) + type.substr(1);
    auto p = pack / dir / (dir + id) / (type + L".xml");
    original[p] = xml(utf8(type), open);
    opened[p] = xml(utf8(type), true);
    saveText(p, original[p]);
    return p;
  };
  const auto pack = game.options / L"A001";
  const auto base = add(game.base, L"Music", L"0001");
  for (auto type :
       {L"Music", L"Event", L"Chara", L"NamePlate", L"AvatarAccessory",
        L"Trophy", L"MapIcon", L"SystemVoice", L"Stage"})
    add(pack, type, L"0001");
  const auto existing = add(pack, L"Music", L"000002", true);
  // Make a single transaction whose manifest exceeds the old 8 KiB read limit.
  for (int i = 2; i <= 56; ++i)
    add(pack, L"Trophy", L"000000" + (i < 10 ? W(L"0") : W()) + to_wstring(i));

  const S field = "<defaultHave>false</defaultHave>";
  const std::vector<S> invalid{
      "<StageData/>",
      "<StageData>" + field + field + "</StageData>",
      "<StageData><!-- " + field + " --></StageData>",
      "<StageData><child>" + field + "</child></StageData>",
      "<StageData><defaultHave><![CDATA[false]]></defaultHave></StageData>",
      "<!DOCTYPE StageData><StageData>" + field + "</StageData>",
      "<StageData>" + field + "</Broken>"};
  for (size_t i = 0; i < invalid.size(); ++i) {
    auto p = pack / L"stage" / (L"stage" + to_wstring(1000 + i)) / L"Stage.xml";
    saveText(p, invalid[i]);
    opened[p] = original[p] = invalid[i];
  }
  auto checkFiles = [&](const std::map<Path, S>& expected) {
    for (const auto& [file, contents] : expected)
      requireResource(readText(file) == contents,
                      "unexpected XML byte changes");
    requireResource(readText(ini) == config,
                    "resource writes changed the game configuration");
  };

  for (auto key : {L"../Music.xml", L"unlock_A001_Music_0001.xml:stream",
                   L"unlock_A001_Music_1.xml", L"unlock_A001_Music_00/1.xml",
                   L"unlock_A001_Unknown_0001.xml", L"segatools.ini"}) {
    requireResource(!unlock::isKey(key), "unsafe resource key");
    mustReject([&] { unlock::path(game, key); }, "unsafe resource path");
  }
  std::stop_source cancelled;
  cancelled.request_stop();
  bool started = false;
  const auto skippedScan = unlock::scan(
      game, {}, [&](size_t, size_t) { started = true; }, cancelled.get_token());
  requireResource(!started && skippedScan.entries.empty(),
                  "pre-cancelled resource scan should not start");
  std::stop_source during;
  size_t lastProgress = 0;
  auto stopPartway = [&](size_t done, size_t total) {
    lastProgress = done;
    if (done && done < total) during.request_stop();
  };
  const auto partial = unlock::scan(game, {}, stopPartway, during.get_token());
  requireResource(lastProgress == 64 && partial.entries.empty() &&
                      partial.skippedByPack.empty(),
                  "cancelled resource scan discards partial results");
  auto inv = unlock::scan(game);
  requireResource(inv.entries.size() == 66 && inv.skipped[8] == invalid.size(),
                  "resource inventory");
  requireResource(unlock::scan(game, L"A000").entries.size() == 1,
                  "base pack filter");
  auto changes = unlock::plan(game, inv.entries, true);
  requireResource(changes.size() == 65, "skip already open resources");
  checkFiles(original);

  auto bad = changes.back();
  bad.data.push_back('\n');
  mustReject([&] { store.apply(L"tampered", {bad}); },
             "allowlisted fields only");
  saveText(base, original.at(base) + "\r\n");
  mustReject([&] { unlock::plan(game, inv.entries, true); },
             "reject stale inventory");
  mustReject([&] { store.apply(L"stale", changes); }, "reject stale changes");
  saveText(base, original.at(base));
  checkFiles(original);
  requireResource(store.list().empty(), "preflight failure created a backup");

  store.apply(L"资源解锁", std::move(changes));
  checkFiles(opened);
  const auto backups = store.list();
  requireResource(backups.size() == 1 && backups.front().files.size() == 65,
                  "batch backup missing");
  const auto& first = backups.front();
  requireResource(fs::file_size(first.folder / L"snapshot.txt") > 8192,
                  "manifest too small");
  inv = unlock::scan(game);
  requireResource(unlock::plan(game, inv.entries, true).empty(),
                  "unlock must be idempotent");
  auto relock = unlock::plan(game, inv.entries, false);
  requireResource(relock.size() == 65, "relock must exclude A000");
  store.apply(L"重新锁定", std::move(relock));
  auto locked = original;
  locked[base] = opened.at(base);
  locked[existing] = xml("Music", false);
  checkFiles(locked);
  for (const auto& backup : store.list())
    if (backup.title == L"重新锁定") store.restore(backup);
  checkFiles(opened);

  saveText(base, opened.at(base) + "\r\n");
  mustReject([&] { store.restore(first); }, "restore overwrote later edits");
  saveText(base, opened.at(base));
  checkFiles(opened);
  store.restore(first);
  checkFiles(original);
  auto retry = unlock::plan(game, unlock::scan(game).entries, true);
  bool interrupted = false;
  mustReject(
      [&] {
        store.apply(L"rollback", std::move(retry), false,
                    [&](size_t done, size_t total) {
                      if (done > 3 * total / 4) {
                        interrupted = true;
                        throw std::runtime_error("simulated interruption");
                      }
                    });
      },
      "interrupted commit was not reported");
  requireResource(interrupted, "rollback test did not reach commit");
  checkFiles(original);
  std::cout << "Nine resource classes, XML preservation, relock and batch "
               "restore OK\n";
}
}  // namespace chu
