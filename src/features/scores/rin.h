#ifndef UNI_TOOL_SRC_FEATURES_SCORES_RIN_H_
#define UNI_TOOL_SRC_FEATURES_SCORES_RIN_H_

#include "core/core.h"
#include <QJsonObject>
#include <QString>

namespace chu::rin {
struct Card {
  qint64 id;
  QString label;
};
struct Record {
  int musicId, level, score, constant, rating;
  QString title, artist;
};
struct Board {
  QString name, version;
  int rating, peak;
  std::vector<Record> best, current;
};
struct Session {
  QString token, challenge;
  std::vector<Card> cards;
  size_t selected = 0;
  std::optional<Board> board;
};
struct Expired : std::runtime_error {
  Expired() : std::runtime_error("登录已过期，请重新登录 RinNET。") {}
};

// Only the transport knows the portal host. GET requests have an empty body.
struct Response {
  int status;
  QJsonObject json;
};
using Transport = std::function<Response(const QString&, const QString&,
                                         const QJsonObject&)>;
Response send(const QString& path, const QString& token, const QJsonObject& body);

class Client {
 public:
  explicit Client(std::stop_token stop, Transport transport = send)
      : stop_(stop), transport_(std::move(transport)) {}
  Session login(QString account, QString password) const;
  Session verify(QString challenge, QString code) const;
  Session query(Session session, size_t index) const;

 private:
  QJsonObject call(const QString& path, const QString& token = {},
                   const QJsonObject& body = {}) const;
  Session authorize(QJsonObject result) const;
  void loadCards(Session& session) const;
  std::stop_token stop_;
  Transport transport_;
};
}  // namespace chu::rin

#endif  // UNI_TOOL_SRC_FEATURES_SCORES_RIN_H_
