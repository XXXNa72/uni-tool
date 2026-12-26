#include "features/scores/rin.h"

#include <winhttp.h>
#include <QJsonArray>
#include <QJsonDocument>
#include <QVersionNumber>
#include <set>

namespace chu::rin {
namespace {
using Handle = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;

void requireHttp(bool ok) {
  if (ok) return;
  if (GetLastError() == ERROR_WINHTTP_SECURE_FAILURE)
    fail(L"无法确认 RinNET 网站的身份，已停止连接。");
  fail(L"暂时连不上 RinNET，请检查网络后重试。");
}

[[noreturn]] void invalid() {
  fail(L"没有读到完整的 RinNET 数据，请稍后重试。");
}

int field(const QJsonObject& obj, const char* name, int upper = 10000) {
  int value = obj.value(name).toInt(-1);
  if (value < 0 || value > upper) invalid();
  return value;
}

std::vector<Record> records(QJsonValue group, size_t limit) {
  if (!group.isArray()) invalid();
  std::set<std::pair<int, int>> seen;
  std::vector<Record> result;
  for (const auto& value : group.toArray()) {
    auto item = value.toObject();
    int id = field(item, "musicId", INT_MAX);
    if (!id) continue;  // RinNET may pad an incomplete list with empty slots.
    int level = field(item, "level", 4);
    if (!seen.emplace(id, level).second) continue;
    result.push_back({id, level, field(item, "score", 1010000),
                      field(item, "ratingBase"), field(item, "rating"),
                      item.value("musicName").toString().left(256),
                      item.value("artistName").toString().left(256)});
  }
  std::ranges::stable_sort(result, std::greater{}, &Record::rating);
  if (result.size() > limit) result.resize(limit);
  return result;
}
}  // namespace

Response send(const QString& path, const QString& token, const QJsonObject& body) {
  Handle session(WinHttpOpen(L"uni-tool/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                             nullptr, nullptr, 0), WinHttpCloseHandle);
  requireHttp(session && WinHttpSetTimeouts(session.get(), 5000, 6000, 8000, 12000));
  Handle connection(WinHttpConnect(session.get(), L"portal.naominet.live",
                                   INTERNET_DEFAULT_HTTPS_PORT, 0),
                    WinHttpCloseHandle);
  requireHttp(bool(connection));
  const bool post = !body.isEmpty();
  Handle request(WinHttpOpenRequest(connection.get(), post ? L"POST" : L"GET",
                                    path.toStdWString().c_str(), nullptr, nullptr,
                                    nullptr, WINHTTP_FLAG_SECURE),
                 WinHttpCloseHandle);
  DWORD disabled = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES |
                   WINHTTP_DISABLE_AUTHENTICATION;
  requireHttp(request && WinHttpSetOption(request.get(), WINHTTP_OPTION_DISABLE_FEATURE,
                                          &disabled, sizeof(disabled)));
  W headers = L"Accept: application/json\r\n";
  if (post) headers += L"Content-Type: application/json\r\n";
  if (!token.isEmpty()) headers += L"Authorization: Bearer " + token.toStdWString() + L"\r\n";
  auto data = post ? QJsonDocument(body).toJson(QJsonDocument::Compact) : QByteArray{};
  auto size = static_cast<DWORD>(data.size());
  requireHttp(WinHttpSendRequest(request.get(), headers.c_str(), DWORD(-1),
                                 size ? data.data() : nullptr, size, size, 0) &&
              WinHttpReceiveResponse(request.get(), nullptr));
  DWORD status = 0, length = sizeof(status);
  requireHttp(WinHttpQueryHeaders(request.get(),
                                  WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                  nullptr, &status, &length, nullptr));
  QByteArray bytes;
  char chunk[16384];
  DWORD count = 0;
  do {
    requireHttp(WinHttpReadData(request.get(), chunk, sizeof(chunk), &count));
    bytes.append(chunk, count);
    if (bytes.size() > 2 * 1024 * 1024) invalid();
  } while (count);
  return {int(status), QJsonDocument::fromJson(bytes).object()};
}

QJsonObject Client::call(const QString& path, const QString& token,
                         const QJsonObject& body) const {
  if (stop_.stop_requested()) fail(L"已取消查询。");
  auto [status, json] = transport_(path, token, body);
  const int code = json.value("status").toObject().value("code").toInt();
  switch (code) {
    case 34011:
    case 34016:
      fail(L"账号或密码不对，请检查后重试。");
    case 34015:
      fail(L"验证码不正确或已过期，请输入新验证码。");
    case 34031:
    case 34033:
      fail(L"账号暂时无法查分，请先到 RinNET 网页查看账号提示。");
    case 94011:
      throw Expired();
    case 34292:
      fail(L"尝试次数过多，请稍后重试。");
  }
  if (status == 401 && !token.isEmpty()) throw Expired();
  if (status == 401) fail(L"登录失败，请检查账号、密码或验证码。");
  if (status == 429) fail(L"查询太频繁了，请稍后重试。");
  if (status < 200 || status >= 300)
    fail(L"RinNET 暂时无法完成请求，请稍后重试。");
  if (json.isEmpty()) invalid();
  if (!json.contains("status")) return json;
  if (code == 34014 && path == "/api/auth/signin")
    return {{"challenge", json.value("data").toObject().value("totpToken")}};
  if (code != 92001 || !json.value("data").isObject())
    fail(L"RinNET 没有返回可用的资料，请登录网页核对账号和卡片。");
  return json.value("data").toObject();
}

Session Client::login(QString account, QString password) const {
  if (account.trimmed().isEmpty() || password.isEmpty())
    fail(L"请输入 RinNET 账号和密码。");
  return authorize(call("/api/auth/signin", {},
                        {{"usernameOrEmail", account.trimmed()}, {"password", password}}));
}

Session Client::verify(QString challenge, QString code) const {
  if (challenge.isEmpty() || code.trimmed().isEmpty()) fail(L"请输入验证码。");
  return authorize(call("/api/auth/signin/totp", {},
                        {{"totpToken", challenge}, {"code", code.trimmed()}}));
}

Session Client::authorize(QJsonObject result) const {
  Session session;
  session.challenge = result.value("challenge").toString();
  if (!session.challenge.isEmpty()) return session;
  session.token = result.value("accessToken").toString();
  if (session.token.isEmpty() || session.token.size() > 16384 ||
      result.value("tokenType").toString().compare("Bearer", Qt::CaseInsensitive))
    invalid();
  for (auto c : session.token)
    if (c.unicode() < 33 || c.unicode() > 126) invalid();
  const auto status = call("/api/account/status", session.token);
  if (status.value("banned").toBool(true) || status.value("eulaRequired").toBool(true))
    fail(L"请先登录 RinNET 网页处理账号提示，再回来查询。");
  loadCards(session);
  return session;
}

void Client::loadCards(Session& session) const {
  auto cards = call("/api/user/me", session.token).value("cards");
  if (!cards.isArray()) invalid();
  std::set<qint64> profiles;
  for (auto value : cards.toArray()) {
    const auto item = value.toObject();
    const auto id = item.value("extId").toInteger();
    if (id <= 0) invalid();
    // Aliases share one score profile. Retain only its ID and a display hint.
    if (!profiles.insert(id).second) continue;
    auto name = QString("卡片 %1").arg(session.cards.size() + 1);
    const auto code = item.value("luid").toString();
    if (code.size() > 4) name += "    ·    尾号 " + code.right(4);
    session.cards.push_back({id, name});
    if (item.value("default").toBool()) session.selected = session.cards.size() - 1;
  }
}

Session Client::query(Session session, size_t index) const {
  if (session.token.isEmpty()) throw Expired();
  if (index >= session.cards.size()) fail(L"请先选择账号下的卡片。");
  const auto id = session.cards[index].id;
  const auto suffix = "?aimeId=" + QString::number(id);
  auto profile = call("/api/game/chuni/v2/profile" + suffix, session.token);
  const auto version = profile.value("lastRomVersion").toString();
  if (version.isEmpty()) fail(L"这张卡还没有可查询的游玩记录。");
  if (QVersionNumber::fromString(version) < QVersionNumber(2, 30))
    fail(L"这张卡最后游玩的版本还不支持 B50。");
  auto scores = call("/api/game/chuni/v2/verse-rating" + suffix, session.token);
  session.selected = index;
  session.board = Board{profile.value("userName").toString().left(64), version.left(20),
                        field(profile, "playerRating"), field(profile, "highestRating"),
                        records(scores.value("old"), 30), records(scores.value("new"), 20)};
  return session;
}
}  // namespace chu::rin
