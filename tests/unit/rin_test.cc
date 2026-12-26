#include "support.h"
#include "ui/ui.h"

#include <QDir>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QThread>

namespace chu::tests {
namespace {
using namespace rin;
const QString mainCode(20, '1'), extraCode(20, '2'), otherCode(20, '3');

Response wrap(QJsonObject data, int code = 92001) {
  return {200, {{"status", QJsonObject{{"code", code}}}, {"data", data}}};
}

QJsonObject song(int id, int level, int value) {
  return {{"musicId", id}, {"level", level}, {"score", 1007500},
          {"musicName", "Example song with a very long title and a subtitle"},
          {"artistName", "Artist"}, {"ratingBase", value - 200}, {"rating", value}};
}

struct Portal {
  int requests = 0, writes = 0;
  bool totp = false, multiple = false, expired = false, malformed = false;
  bool noCards = false;
  QString id;
  Response operator()(const QString& path, const QString& token,
                      const QJsonObject& body) {
    ++requests;
    if (path.startsWith("/api/auth/signin")) {
      if (!token.isEmpty()) return {400, {}};
      if (path == "/api/auth/signin") {
        if (body.value("usernameOrEmail") != "test" || body.value("password") != "pw")
          return wrap({}, 34011);
        if (totp) return wrap({{"totpToken", "challenge"}}, 34014);
      } else if (path != "/api/auth/signin/totp" ||
                 body.value("totpToken") != "challenge" || body.value("code") != "123456") {
        return wrap({}, 34015);
      }
      return wrap({{"tokenType", "Bearer"}, {"accessToken", "test-only"}});
    }
    if (token != "test-only" || expired) return {401, {}};
    if (!body.isEmpty()) {
      ++writes;
      return {400, {}};
    }
    if (path == "/api/account/status")
      return wrap({{"banned", false}, {"eulaRequired", false}});
    if (path == "/api/user/me") {
      QJsonArray cards{QJsonObject{{"extId", 7}, {"luid", mainCode},
                                  {"cardExternalList", QJsonArray{
                                      QJsonObject{{"luid", extraCode}}}}}};
      if (multiple)
        cards.append(QJsonObject{{"extId", 8}, {"luid", otherCode}, {"default", true}});
      if (noCards) cards = {};
      return wrap({{"cards", cards}});
    }
    if (path.startsWith("/api/game/chuni/v2/profile?aimeId=")) {
      id = path.section('=', -1);
      return {200, {{"userName", "Test Player"}, {"lastRomVersion", "2.50.00"},
                    {"playerRating", 1601}, {"highestRating", 1612}}};
    }
    if (path == "/api/game/chuni/v2/verse-rating?aimeId=" + id) {
      QJsonArray best{QJsonObject{{"musicId", 0}}, song(1, 3, 1610), song(1, 4, 1640)};
      for (int i = 2; i <= 31; ++i) best.append(song(i, 3, 1610 - i));
      QJsonArray current{song(40, 2, 1580), song(40, 2, 1580)};
      if (malformed) current.append(song(41, 8, 1500));
      return {200, {{"old", best}, {"new", current}}};
    }
    return {404, {}};
  }
};

void scorePage() {
  QTemporaryDir scratch(QDir::currentPath() + "/build/score-page-XXXXXX");
  check(scratch.isValid(), "isolated RinNET page");
  Portal portal;
  portal.multiple = true;
  Window window(scratch.path().toStdWString(), {}, std::ref(portal));
  window.setAttribute(Qt::WA_DontShowOnScreen);
  window.resize(960, 620);
  window.navigate(Scores);
  window.show();
  settle();
  auto waitFor = [&](QString text) -> QPushButton* {
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 5000) {
      settle();
      for (auto btn : window.findChildren<QPushButton*>())
        if (btn->isVisible() && btn->text() == text) return btn;
      QThread::msleep(2);
    }
    throw std::runtime_error("score page did not reach " + text.toStdString());
  };
  auto edit = [&](QString name) {
    auto field = window.findChild<QLineEdit*>(name);
    check(field != nullptr, "score page input");
    return field;
  };
  edit("rinAccount")->setText("test");
  check(edit("rinPassword")->echoMode() == QLineEdit::Password, "secret input");
  edit("rinPassword")->setText("pw");
  waitFor("登录")->click();
  auto go = waitFor("查询成绩");
  auto cards = window.findChild<QComboBox*>("rinCards");
  check(cards && cards->count() == 2 && cards->currentIndex() == 1 &&
            !cards->itemText(0).contains(mainCode) && !window.findChild<QLineEdit*>("rinCard"),
        "only profiles of signed-in account with default selected");
  cards->setCurrentIndex(1);
  go->click();
  waitFor("刷新成绩");
  auto mode = window.findChild<QComboBox*>("themeMode");
  for (auto size : {QSize(960, 620), QSize(1180, 780)}) {
    window.resize(size);
    mode->setCurrentIndex(size.width() == 960 ? 2 : 1);
    settle();
    auto scroll = window.findChild<QScrollArea*>();
    check(scroll->horizontalScrollBar()->maximum() == 0, "score grid fits viewport");
    int scores = 0;
    for (auto label : window.findChildren<QLabel*>()) {
      check(!label->text().contains(otherCode), "no visible card number");
      if (label->text() == "1,007,500") ++scores;
    }
    check(scores == 31, "show all populated B50 cards");
  }
  waitFor("换卡")->click();
  waitFor("退出登录")->click();
  waitFor("登录");
  check(!window.findChild<QComboBox*>("rinCards") && !window.dirty(),
        "logout clears cards without touching settings");
  auto login = [&] {
    edit("rinAccount")->setText("test");
    edit("rinPassword")->setText("pw");
    waitFor("登录")->click();
  };
  portal.multiple = false;
  login();
  waitFor("刷新成绩");
  check(portal.id == "7" && !window.findChild<QComboBox*>("rinCards"),
        "one profile opens B50 automatically even with aliases");
  waitFor("退出登录")->click();
  waitFor("登录");
  portal.noCards = true;
  portal.id.clear();
  login();
  waitFor("管理卡片");
  check(portal.id.isEmpty() && !portal.writes, "empty account only offers website help");
}
}  // namespace

void rinTests() {
  Portal portal;
  portal.totp = true;
  Client client({}, std::ref(portal));
  rejects([&] { client.login("test", "invalid"); }, "failed login");
  auto pending = client.login("test", "pw");
  check(pending.token.isEmpty() && pending.challenge == "challenge", "TOTP required");
  rejects([&] { client.verify(pending.challenge, "000000"); }, "invalid TOTP");
  auto session = client.verify(pending.challenge, "123456");
  check(session.cards.size() == 1 && session.cards.front().id == 7 &&
            !session.cards.front().label.contains(mainCode), "one profile for aliases");
  int before = portal.requests;
  rejects([&] { client.query(session, 1); }, "reject arbitrary card");
  check(portal.requests == before && !portal.writes, "no request outside the account");
  auto result = client.query(session, 0);
  check(portal.id == "7" && !portal.writes && result.board &&
            result.board->rating == 1601 && result.board->best.size() == 30 &&
            result.board->best.front().level == 4 && result.board->best[1].level == 3 &&
            result.board->current.size() == 1, "B30 + N20 uses server data and card ID");
  portal.multiple = true;
  auto multi = client.verify(pending.challenge, "123456");
  check(multi.cards.size() == 2 && multi.selected == 1, "default profile preselected");
  auto second = client.query(multi, 1);
  check(second.selected == 1 && !portal.writes && portal.id == "8",
        "query second profile without changing server settings");
  Client unsafeToken({}, [](const QString&, const QString&, const QJsonObject&) {
    return wrap({{"tokenType", "Bearer"}, {"accessToken", "invalid\r\nheader"}});
  });
  rejects([&] { unsafeToken.login("test", "pw"); }, "reject malformed login token");
  portal.malformed = true;
  rejects([&] { client.query(multi, 0); }, "reject malformed chart");
  portal.expired = true;
  bool expired = false;
  try {
    client.query(multi, 0);
  } catch (const Expired&) {
    expired = true;
  }
  check(expired, "session expiry prompts reauthentication");
  std::stop_source cancelled;
  cancelled.request_stop();
  before = portal.requests;
  Client stopped(cancelled.get_token(), std::ref(portal));
  rejects([&] { stopped.login("test", "pw"); }, "cancel before send");
  check(before == portal.requests, "cancelled request never sent");
  scorePage();
}
}  // namespace chu::tests
