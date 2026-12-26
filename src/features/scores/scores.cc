#include "ui/widgets.h"

#include <QDesktopServices>
#include <QGridLayout>
#include <QProgressBar>
#include <QUrl>

namespace chu {
using namespace ui;
namespace {
QString rating(int value) { return QString::number(value / 100., 'f', 2); }

QLineEdit* input(QString name, QString hint, bool secret = false) {
  auto edit = new QLineEdit;
  edit->setObjectName(name);
  edit->setPlaceholderText(hint);
  edit->setAccessibleName(hint);
  edit->setMinimumHeight(34);
  if (secret) edit->setEchoMode(QLineEdit::Password);
  return edit;
}

class Title final : public QLabel {
 public:
  explicit Title(QString text) : text_(std::move(text)) {
    setObjectName("bold");
    setTextFormat(Qt::PlainText);
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  }
  void resizeEvent(QResizeEvent* event) override {
    QLabel::resizeEvent(event);
    setText(fontMetrics().elidedText(text_, Qt::ElideRight, width()));
  }

 private:
  QString text_;
};

void addRecords(QVBoxLayout* parent, const std::vector<rin::Record>& list,
                QString heading, int capacity, const std::map<int, Path>& covers) {
  auto head = row();
  head->addWidget(label(heading, "cardTitle"));
  head->addWidget(label(QString("%1 / %2").arg(list.size()).arg(capacity), "hint"));
  head->addStretch();
  int sum = 0;
  for (const auto& item : list) sum += item.rating;
  head->addWidget(label("平均 " + QString::number(sum / (100. * capacity), 'f', 4),
                        "muted"));
  parent->addLayout(head);
  if (list.empty()) {
    parent->addWidget(label("暂无上榜成绩", "hint"));
    return;
  }
  auto grid = new QGridLayout;
  grid->setHorizontalSpacing(10);
  grid->setVerticalSpacing(9);
  for (int i = 0; i < 3; ++i) grid->setColumnStretch(i, 1);
  parent->addLayout(grid);
  static const char* difficulty[] = {"BASIC", "ADV", "EXP", "MAS", "ULT"};
  static const char* colors[] = {"#169663", "#cd8715", "#dc4452", "#914ecc", "#535d73"};
  int index = 0;
  for (const auto& item : list) {
    auto card = box();
    grid->addWidget(card, index / 3, index % 3);
    auto layout = row(card, 10, 9);
    auto cover = label({});
    cover->setFixedSize(52, 52);
    QPixmap jacket;
    if (auto found = covers.find(item.musicId); found != covers.end())
      jacket = image(found->second, true);
    cover->setAlignment(Qt::AlignCenter);
    if (jacket.isNull())
      cover->setPixmap(symbol(0xe8d6, 25));
    else
      cover->setPixmap(jacket.scaled(cover->size(), Qt::KeepAspectRatio,
                                     Qt::SmoothTransformation));
    layout->addWidget(cover);
    auto details = column(nullptr, 0, 3);
    layout->addLayout(details, 1);
    auto title = item.title.isEmpty() ? QString("ID %1").arg(item.musicId) : item.title;
    auto song = new Title(QString("#%1  ").arg(++index) + title);
    song->setToolTip((title + "\n" + item.artist).toHtmlEscaped());
    details->addWidget(song);
    auto info = row(nullptr, 0, 4);
    auto badge = label(difficulty[item.level], "caption");
    badge->setStyleSheet(QString("color:white;background:%1;border-radius:4px;"
                                 "font-weight:600;padding:1px 5px;")
                             .arg(colors[item.level]));
    info->addWidget(badge);
    info->addWidget(label(QString::number(item.constant / 100., 'f', 1), "muted"));
    info->addStretch();
    details->addLayout(info);
    auto score = row(nullptr, 0, 5);
    score->addWidget(label(number(item.score)));
    score->addStretch();
    auto value = label(rating(item.rating), "bold");
    value->setStyleSheet("color:palette(link);");
    score->addWidget(value);
    details->addLayout(score);
  }
}
}  // namespace

void Window::runRin(QString message,
                    std::function<rin::Session(const rin::Client&)> work) {
  if (rinTask.valid()) return;
  rinTask.start(
      [transport = rinTransport, work = std::move(work)](std::stop_token stop) {
        return work(rin::Client(stop, transport));
      },
      [this] {
        rinMessage.clear();
        try {
          rinSession = rinTask.get();
          if (rinSession.cards.size() == 1 && !rinSession.board) {
            queryRin(0);
            return;
          }
        } catch (const rin::Expired& e) {
          rinSession = {};
          rinMessage = QString::fromUtf8(e.what());
        } catch (const std::exception& e) {
          rinMessage = QString::fromUtf8(e.what());
        }
        if (page == Scores) navigate(Scores);
      });
  rinMessage = message;
  if (page == Scores) navigate(Scores);
}

void Window::queryRin(size_t index) {
  if (rinTask.valid()) return;
  rinSession.board.reset();
  runRin("正在查询成绩…", [session = rinSession, index](const rin::Client& client) {
    return client.query(session, index);
  });
}

void Window::scores() {
  section("玩家成绩", "RinNET   /   BEST 50     ·     旧曲 30 张与新曲 20 张谱面");
  if (rinTask.valid()) {
    content->addWidget(label(rinMessage, "hint"));
    auto progress = new QProgressBar;
    progress->setRange(0, 0);
    progress->setFixedHeight(5);
    content->addWidget(progress);
    content->addWidget(button("取消", [this] {
      rinTask.cancel();
      rinMessage.clear();
      navigate(Scores);
    }), 0, Qt::AlignLeft);
    return;
  }
  if (!rinMessage.isEmpty()) {
    auto message = label(rinMessage, "alert");
    message->setWordWrap(true);
    content->addWidget(message);
  }
  auto logout = [this] {
    rinSession = {};
    rinMessage.clear();
    navigate(Scores);
  };
  if (rinSession.token.isEmpty()) {
    const bool verify = !rinSession.challenge.isEmpty();
    auto panel = group(content, verify ? "两步验证" : "登录 RinNET", 0xe77b,
                       "portal.naominet.live");
    auto fields = column(nullptr, 0, 12);
    fields->setContentsMargins(18, 17, 18, 19);
    panel->addLayout(fields);
    auto form = row();
    auto actions = row();
    fields->addLayout(form);
    fields->addLayout(actions);
    if (verify) {
      auto code = input("rinTotp", "请输入验证器中的动态验证码", true);
      code->setMaxLength(12);
      form->addWidget(code);
      auto submit = button("验证", [this, code] {
        auto value = code->text();
        code->clear();
        runRin("正在验证…", [challenge = rinSession.challenge, value](const rin::Client& c) {
          return c.verify(challenge, value);
        });
      }, 0, "primary");
      form->addWidget(submit);
      connect(code, &QLineEdit::returnPressed, submit, &QPushButton::click);
      actions->addWidget(button("返回登录", logout, 0, "flat"));
    } else {
      auto account = input("rinAccount", "用户名或邮箱");
      auto password = input("rinPassword", "RinNET 密码", true);
      account->setMaxLength(256);
      password->setMaxLength(1024);
      form->addWidget(account, 1);
      form->addWidget(password, 1);
      auto submit = button("登录", [this, account, password] {
        if (account->text().trimmed().isEmpty() || password->text().isEmpty())
          fail(L"请输入 RinNET 账号和密码。");
        auto secret = password->text();
        password->clear();
        runRin("正在登录 RinNET…", [user = account->text(), secret](const rin::Client& c) {
          return c.login(user, secret);
        });
      }, 0, "primary");
      form->addWidget(submit);
      connect(password, &QLineEdit::returnPressed, submit, &QPushButton::click);
      actions->addWidget(label("使用自己的 RinNET 账号查询，退出后需重新登录。", "muted"));
    }
    actions->addStretch();
    actions->addWidget(button("打开 RinNET", [] {
      QDesktopServices::openUrl(QUrl("https://portal.naominet.live/"));
    }, 0xe8a7, "flat"));
    return;
  }
  if (!rinSession.board) {
    auto panel = group(content, "游戏档案", 0xe8c7, "RinNET");
    auto actions = row(nullptr, 16);
    panel->addLayout(actions);
    if (rinSession.cards.empty()) {
      auto hint = label("账号下还没有卡片。请先到 RinNET 绑定，再重新登录。", "hint");
      hint->setWordWrap(true);
      actions->addWidget(hint, 1);
      actions->addWidget(button("管理卡片", [] {
        QDesktopServices::openUrl(QUrl("https://portal.naominet.live/cards"));
      }, 0xe8a7));
    } else {
      auto cards = new FilterBox;
      cards->setObjectName("rinCards");
      cards->setAccessibleName("账号下的卡片");
      for (const auto& card : rinSession.cards) cards->addItem(card.label);
      cards->setCurrentIndex(int(rinSession.selected));
      actions->addWidget(cards, 1);
      actions->addWidget(button("查询成绩", [this, cards] {
        if (cards->currentIndex() >= 0) queryRin(size_t(cards->currentIndex()));
      }, 0xe721, "primary"));
    }
    actions->addWidget(button("退出登录", logout, 0, "flat"));
    return;
  }
  const auto& board = *rinSession.board;
  auto panel = box();
  auto info = row(panel, 15, 16);
  auto player = column(nullptr, 0, 4);
  player->addWidget(new Title(board.name));
  player->addWidget(label(rinSession.cards.at(rinSession.selected).label +
                              "  ·  " + board.version, "muted"));
  info->addLayout(player, 1);
  info->addLayout(pair(rating(board.rating), "Rating", "value"));
  info->addLayout(pair(rating(board.peak), "历史最高", "value"));
  info->addWidget(button("刷新成绩", [this] { queryRin(rinSession.selected); }, 0xe72c));
  if (rinSession.cards.size() > 1)
    info->addWidget(button("换卡", [this] {
      rinSession.board.reset();
      navigate(Scores);
    }));
  info->addWidget(button("退出登录", logout, 0, "flat"));
  content->addWidget(panel);
  std::map<int, Path> covers;
  if (data)
    for (const auto& song : data->catalog.songs) covers[song.id] = song.jacket;
  addRecords(content, board.best, "旧曲  BEST 30", 30, covers);
  addRecords(content, board.current, "新曲  NEW 20", 20, covers);
}
}  // namespace chu
