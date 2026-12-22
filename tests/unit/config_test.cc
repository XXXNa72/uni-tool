#include "support.h"
#include <iostream>

namespace chu::tests {
void iniTests() {
  const ServerSettings custom{"music.example.org", "Z123-ABCDE123456"};
  check(custom.ready() && validId("A00E-01B00000001") && !validId("invalid"),
        "generic id");
  for (auto bad : {"AAAA-1234567890#", "AB12-1234567890", "ABCD/01234567890",
                   "AA-A-00000000000"})
    check(!validId(bad), "invalid serial accepted");
  for (auto good : {"localhost", "127.0.0.1", "::1", "2001:db8::a",
                    "sub.domain-1.example", "local.example."})
    check(validAddress(good), "valid address rejected");
  for (auto bad :
       {"", "999.999.1.1", "https://example.org", "ab..cd", "a #x", "host;id",
        "-bad.net", "host:80", "host/path", "host\r\nid=v", "host.."})
    check(!validAddress(bad), "invalid address accepted");
  Ini ini{
      "\xef\xbb\xbf[DNS]\r\n ;default=test\r\n Default  =  old  ; "
      "note\r\naimeDB=legacy\r\n[keychip]\r\nid=old\r\n[other]\r\nt=\x81\x82"};
  auto changed = ini.withServer(custom, true);
  check(changed.server().ready() && changed.server() == custom,
        "custom server");
  check(changed.text.find(
            " Default  =  music.example.org  ; note\r\n; aimeDB=legacy\r\n") !=
            S::npos,
        "comments, spacing and CRLF");
  check(changed.text.substr(0, 3) == "\xef\xbb\xbf" &&
            changed.text.substr(changed.text.size() - 2) == "\x81\x82",
        "legacy bytes and BOM");
  check(changed.withServer(custom, true).text == changed.text, "no-op update");
  check(ini.withServer(custom, false).get("dns", "aimeDB") == "legacy",
        "preserve dedicated AimeDB");
  check(
      ini.withServer({"old", custom.id}, true).get("dns", "aimeDB") == "legacy",
      "ID-only change");
  check(ini.get("dns", "default") == "old",
        "preview must leave original alone");
  rejects([&] { ini.withServer({"http://bad", custom.id}, false); },
          "scheme accepted");
  rejects([&] { ini.withServer({custom.address, ""}, true); },
          "empty serial accepted");
  Ini extra{"[other]\nval=1"};
  extra = extra.withServer({"192.0.2.11", "A00E-01B00000001"}, true);
  extra.set("dns", "more", "1");
  check(extra.server().ready() && extra.get("dns", "more") == "1" &&
            extra.get("other", "val") == "1",
        "insert sections");
  checkLaunchSettings(changed, changed);
  auto otherDriver = changed;
  otherDriver.set("chuniio", "path", "second.dll");
  rejects([&] { checkLaunchSettings(changed, otherDriver); },
          "driver changed outside the tool");
  checkLaunchSettings(otherDriver, otherDriver);
  checkLaunchSettings(extra, extra);
  auto separate = ini.withServer(custom, false);
  checkLaunchSettings(separate, separate);
  rejects([&] { checkLaunchSettings(changed, separate); },
          "AimeDB modified externally");
  rejects([&] { checkLaunchSettings(changed, extra); },
          "server modified externally");
  rejects([&] { checkLaunchSettings(changed, ini); },
          "incomplete settings at launch");
  auto differentID =
      changed.withServer({custom.address, "X123-12345678901"}, true);
  rejects([&] { checkLaunchSettings(changed, differentID); },
          "serial modified externally");
  rejects(
      [] { Ini{"[DNS]\ndefault=test\nDefault=test2\n"}.get("dns", "default"); },
      "duplicate field");
  rejects([] { Ini{"[keychip]\n[KEYCHIP]\n"}.get("keychip", "id"); },
          "duplicate section");
  rejects([&] { ini.set("dns", "default", "\nother=oops"); }, "newline");
  std::cout << "INI tests OK\n";
}
}  // namespace chu::tests
