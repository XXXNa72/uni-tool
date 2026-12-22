#include "ui/widgets.h"
#include <QSignalBlocker>

namespace chu {
using namespace ui;
namespace {
struct Field {
  const char *name, *desc, *section, *key;
  bool inverse = false;
};
const Field toggles[] = {
    {"窗口模式", "关闭后使用全屏。", "gfx", "windowed"},
    {"窗口边框", "仅在窗口模式下生效。", "gfx", "framed"},
    {"120 FPS 模式", "关闭后使用 60 FPS。", "gpio", "dipsw2", true},
    {"模拟局域网", "模拟游戏所需的局域网，可能影响本地对战。", "netenv",
     "enable"},
    {"虚拟读卡器", "启用模拟或自定义读卡器。", "aime", "enable"},
    {"模拟 LED 灯板", "使用原生 LED 灯板时请关闭模拟。", "led", "enable"}};
void launchOption(QVBoxLayout* parent, QString name, QString text,
                  QPushButton* action) {
  auto h = row();
  h->setContentsMargins(16, 9, 16, 9);
  h->addWidget(label(name, "bold"));
  h->addStretch();
  h->addWidget(label(text, "hint"));
  action->setFixedWidth(110);
  h->addWidget(action);
  parent->addLayout(h);
}
}  // namespace
void Window::settings() {
  auto& g = data->game;
  auto& ini = g.ini;
  section("机台设置", "配置服务器、启动方式以及显示与外设选项。");
  auto grid = row(nullptr, 0, 16);
  content->addLayout(grid);
  auto first = column(nullptr, 0, 15);
  auto second = column(nullptr, 0, 15);
  grid->addLayout(first, 1);
  grid->addLayout(second, 1);
  auto service = group(first, "服务器与机台号", 0xe774, "segatools.ini");
  auto form = column(nullptr, 0, 7);
  form->setContentsMargins(16, 13, 16, 14);
  service->addLayout(form);
  auto address = new QLineEdit(q(data->server.address));
  address->setObjectName("serverAddress");
  address->setAccessibleName("服务器地址");
  address->setPlaceholderText("输入服务器域名或 IP 地址");
  address->setClearButtonEnabled(true);
  address->setMinimumWidth(0);
  address->setFixedHeight(36);
  auto hostLabel = label("服务器地址", "bold");
  hostLabel->setBuddy(address);
  form->addWidget(hostLabel);
  form->addWidget(address);
  form->addSpacing(3);
  auto id = new QLineEdit(q(data->server.id));
  id->setObjectName("keychipId");
  id->setAccessibleName("机台号");
  id->setPlaceholderText("XXXX-XXXXXXXXXXX");
  id->setEchoMode(QLineEdit::Password);
  id->setFixedHeight(36);
  id->setMinimumWidth(0);
  auto idLabel = label("机台号", "bold");
  idLabel->setBuddy(id);
  form->addWidget(idLabel);
  auto idRow = row(nullptr, 0, 8);
  idRow->addWidget(id, 1);
  auto reveal = button("显示");
  reveal->setObjectName("showKeychip");
  reveal->setCheckable(true);
  reveal->setFixedSize(62, 36);
  connect(reveal, &QPushButton::toggled, reveal, [id, reveal](bool show) {
    id->setEchoMode(show ? QLineEdit::Normal : QLineEdit::Password);
    reveal->setText(show ? "隐藏" : "显示");
  });
  idRow->addWidget(reveal);
  form->addLayout(idRow);
  auto help = label({}, "muted");
  help->setWordWrap(true);
  help->setObjectName("serverHelp");
  form->addWidget(help);
  if (!ini.get("dns", "aimeDB").empty()) {
    auto extra = row(nullptr, 0, 8);
    extra->addWidget(label("换服时让 AimeDB 跟随新地址", "muted"), 1);
    auto sync = new Toggle("换服时让 AimeDB 跟随新地址", data->syncAime,
                           [this](bool on) { data->syncAime = on; });
    sync->setObjectName("syncAime");
    sync->setToolTip(
        "更换服务器时注释原有的 AimeDB 地址。关闭可保留独立配置。");
    extra->addWidget(sync);
    form->addLayout(extra);
  }
  auto validate = [this, address, id, help] {
    auto& draft = data->server;
    draft.address = address->text().trimmed().toStdString();
    draft.id = id->text().trimmed().toStdString();
    bool hostOK = validAddress(draft.address), idOK = validId(draft.id);
    QString warning = "border:1px solid #cf6d40;";
    address->setStyleSheet(hostOK || draft.address.empty() ? QString()
                                                           : warning);
    id->setStyleSheet(idOK || draft.id.empty() ? QString() : warning);
    if (!hostOK)
      help->setText("请输入域名或 IP，不含协议、端口和路径。");
    else if (!idOK)
      help->setText("机台号格式为 XXXX-XXXXXXXXXXX，支持字母和数字。");
    else
      help->setText(data->serverChanged() ? "点击右上角「保存更改」后生效。"
                                          : "已读取当前配置，机台号默认隐藏。");
    updateStatus();
  };
  connect(address, &QLineEdit::textChanged, address, validate);
  connect(id, &QLineEdit::textChanged, id, validate);
  validate();
  auto startCard = box();
  first->addWidget(startCard);
  auto startBox = column(startCard);
  cardTitle(startBox, "游戏启动", 0xe768)->addWidget(
      button("打开游戏目录", [this] { open(root); }, 0xe838));
  launchOption(startBox, "桌面启动项", fileExists(launcher) ? "已选择" : "未选择",
               button("选择启动项", [this] { chooseLauncher(); }, 0xe8b7));
  startBox->addWidget(line());
  auto driver = button("选择驱动", [this] { chooseDriver(); }, 0xe7fc);
  driver->setObjectName("chooseDriver");
  launchOption(startBox, "控制器驱动",
               data->driver ? "待保存" : driverStatus(g).text, driver);
  auto hint = label("更换驱动后请保存更改，下次启动游戏时生效。", "muted");
  hint->setWordWrap(true);
  first->addWidget(hint);
  auto display = group(second, "显示、网络与外设", 0xe7f4, "segatools.ini");
  for (auto f : toggles) {
    bool on = (ini.get(f.section, f.key, "0") == "1") != f.inverse;
    auto toggle = new Toggle(f.name, on, [this, f](bool yes) {
      data->game.ini.set(f.section, f.key, yes != f.inverse ? "1" : "0");
      updateStatus();
    });
    toggle->setObjectName(QString("%1-%2").arg(f.section, f.key));
    option(display, f.name, f.desc, toggle);
  }
  auto monitor = spin(0, 15, atoi(ini.get("gfx", "monitor", "0").c_str()));
  monitor->setAccessibleName("显示器编号");
  connect(monitor, &QSpinBox::valueChanged, monitor, [this, monitor](int n) {
    guard(monitor, [&] {
      data->game.ini.set("gfx", "monitor", std::to_string(n));
      updateStatus();
    });
  });
  option(display, "显示器编号", "仅全屏生效，0 为主屏。", stepper(monitor),
         true);
  first->addStretch();
  second->addStretch();
}
QString configDiff(const Game& g, const Ini& pending) {
  if (pending.text == g.original) return {};
  Ini previous{g.original};
  QString details = "segatools.ini\n";
  auto add = [&](QString name, const S& section, const S& key) {
    auto a = previous.get(section, key), b = pending.get(section, key);
    if (a == b) return;
    auto format = [&](const S& val) -> QString {
      if (key == "id") return q(masked(val));
      if (key == "aimeDB" && val.empty()) return "跟随默认服务器";
      if (key == "path" && val.empty()) return "未选择";
      if (val.empty()) return "默认";
      if (key == "dipsw2") return val == "1" ? "60 FPS" : "120 FPS";
      if (key == "enable" || key == "windowed" || key == "framed")
        return val == "1" ? "开启" : "关闭";
      return q(val);
    };
    details += "   " + name + "    " + format(a) + " → " + format(b) + "\n";
  };
  add("默认服务器", "dns", "default");
  add("AimeDB", "dns", "aimeDB");
  add("机台号", "keychip", "id");
  add("控制器驱动", "chuniio", "path");
  for (auto& f : toggles) add(f.name, f.section, f.key);
  add("显示器编号", "gfx", "monitor");
  return details + "\n";
}
void Window::saveAll() {
  if (!dirty()) return;
  auto& g = data->game;
  if (data->driver && !fileExists(data->driver->source)) {
    if (page != Settings) navigate(Settings);
    updateStatus("找不到选中的驱动文件，请重新选择");
    return;
  }
  if (data->serverChanged() && !data->server.ready()) {
    if (page != Settings) navigate(Settings);
    updateStatus("请检查服务器地址和机台号，未写入任何更改");
    return;
  }
  auto pending = data->pendingIni();
  QString summary = q(data->app.preview()) + q(data->daemon.preview()) +
                    configDiff(g, pending);
  if (data->driver && data->driver->copy) {
    const auto& driver = *data->driver;
    summary += QString("复制驱动文件\n   %1\n   → %2\n\n")
                   .arg(q(driver.source.wstring()),
                        q((g.bin / driver.name).wstring()));
    if (driver.source.filename() != driver.name)
      summary += "已有同名文件，将保留原文件并给新驱动加上编号。\n\n";
  }
  if (!confirm("保存更改", summary + "将先备份原文件，再写入以上更改。"))
    return;
  std::vector<Change> changes;
  for (auto* m : {&data->app, &data->daemon})
    if (m->dirty()) changes.push_back(m->change(g));
  if (pending.text != g.original || (data->driver && data->driver->copy))
    changes.push_back({iniName,
                       sha(Bytes(g.original.begin(), g.original.end())),
                       Bytes(pending.text.begin(), pending.text.end())});
  Store(local, g).apply(L"保存更改", std::move(changes), false, {},
                        data->driver ? &*data->driver : nullptr);
  notice = "已保存更改并备份原文件";
  refresh();
}
void Window::discard() {
  if (!confirm("放弃更改", "将放弃模组和机台设置中所有未保存的更改。")) return;
  data->game.ini.text = data->game.original;
  data->server = data->game.ini.server();
  data->driver.reset();
  data->syncAime = true;
  for (auto* m : {&data->app, &data->daemon}) {
    m->values = m->original;
    m->count = m->oldCount;
  }
  navigate(page);
  updateStatus("已放弃未保存的更改");
}
}  // namespace chu
