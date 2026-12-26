#include "ui/widgets.h"
#include "ui/theme.h"
#include "ui/task_dialog.h"
#include "features/constants/constants.h"
#include <QFile>
#include <QScopeGuard>
#include <QScreen>
#include <QStyleHints>
#include <QSettings>
#include <QProgressBar>
#include <QPixmapCache>

namespace chu {
using namespace ui;
namespace {
const QString pages[] = {"首页",   "模组管理", "机台设置", "乐曲库",
                         "扩展包", "资源解锁", "游戏截图", "玩家成绩", "备份与恢复"};
const int icons[] = {0xe80f, 0xe8f1, 0xe713, 0xe8d6,
                     0xe7b8, 0xe785, 0xeb9f, 0xe735, 0xe81c};
static_assert(std::size(pages) == PageCount && std::size(icons) == PageCount);
S preference(Path path) {
  try {
    return trim(readText(path, 4096));
  } catch (...) {
    return {};
  }
}
QIcon appIcon() {
  // Load the native sizes separately. The small frames have a closer crop.
  QIcon result;
  for (int size : {16, 20, 24, 32, 40, 48, 64, 96, 128, 256}) {
    auto h = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr),
                                           MAKEINTRESOURCEW(1), IMAGE_ICON,
                                           size, size, 0));
    if (!h) continue;
    const auto frame = QImage::fromHICON(h);
    DestroyIcon(h);
    if (!frame.isNull()) result.addPixmap(QPixmap::fromImage(frame));
  }
  return result;
}
}  // namespace
Window::Window(Path base, MoveToTrash trash, rin::Transport transport)
    : local(std::move(base)),
      moveToTrash(std::move(trash)),
      resultCapture([this](Path path) { resultSaved(std::move(path)); },
                    [this](QImage& frame) { runtimeHost.paintResult(frame); }),
      rinTransport(std::move(transport)) {
  if (!moveToTrash)
    moveToTrash = [](const Path& p) { return QFile::moveToTrash(q(p.wstring())); };
  root = wide(preference(local / L"root.txt"));
  if (root.empty()) root = defaultRoot;
  launcher = wide(preference(local / L"launcher.txt"));
  closeToTray = preference(local / L"close-to-tray.txt") != "0";
  setWindowTitle(productName);
  if (QApplication::windowIcon().isNull())
    QApplication::setWindowIcon(appIcon());
  setObjectName("window");

  setMinimumSize(960, 600);
  auto available = screen()->availableGeometry().size();
  resize(std::min(1180, available.width() - 32),
         std::min(744, available.height() - 52));
  auto outer = column(this);
  auto main = row(nullptr, 0, 0);
  outer->addLayout(main, 1);
  auto side = box("sidebar");
  side->setFixedWidth(218);
  main->addWidget(side);
  auto left = column(side, 0, 2);
  left->setContentsMargins(12, 16, 12, 10);
  auto brand = row();
  brand->setContentsMargins(7, 0, 0, 17);
  auto logo = label({});
  logo->setPixmap(windowIcon().pixmap(QSize(41, 41), devicePixelRatioF()));
  brand->addWidget(logo);
  brand->addLayout(pair(productName, "CHUNITHM 管理工具", "brand"), 1);
  left->addLayout(brand);
  for (int i = 0; i < PageCount; ++i) {
    if (i == ModPage || i == Music || i == History) {
      left->addSpacing(7);
      left->addWidget(line());
      left->addSpacing(6);
      left->addWidget(label(i == ModPage ? "游戏管理"
                            : i == Music ? "内容管理"
                                         : "维护",
                            "group"));
      left->addSpacing(2);
    }
    auto b =
        button("  " + pages[i], [this, i] { navigate(Page(i)); }, 0, "nav");
    b->setCheckable(true);
    b->setAutoExclusive(true);
    b->setFixedHeight(36);
    b->setIconSize({18, 18});
    b->setAccessibleName(pages[i]);
    nav[i] = b;
    left->addWidget(b);
  }
  left->addStretch();
  auto bottom = row();
  bottom->setContentsMargins(5, 0, 6, 0);
  themeMode = new FilterBox;
  themeMode->setObjectName("themeMode");
  themeMode->setAccessibleName("外观模式");
  themeMode->setToolTip("切换浅色或夜间模式，也可以跟随 Windows 设置");
  themeMode->setFixedSize(124, 30);
  themeMode->setIconSize({15, 15});
  themeMode->addItem("跟随系统", "system");
  themeMode->addItem("浅色模式", "light");
  themeMode->addItem("夜间模式", "dark");
  const auto saved = preference(local / L"theme.txt");
  themeMode->setCurrentIndex(saved == "dark" ? 2 : saved == "light" ? 1 : 0);
  bottom->addWidget(themeMode);
  connect(themeMode, &QComboBox::currentIndexChanged, this, [this] {
    applyTheme();
    guard(this, [this] {
      saveText(local / L"theme.txt",
               themeMode->currentData().toString().toStdString());
    });
  });
  connect(
      QApplication::styleHints(), &QStyleHints::colorSchemeChanged, this,
      [this] {
        // Qt updates its platform palette after notifying observers.
        applyTheme();
      },
      Qt::QueuedConnection);
  bottom->addStretch();
  bottom->addWidget(label("v1.0.0", "caption"));
  left->addLayout(bottom);
  auto right = column();
  main->addLayout(right, 1);
  auto header = box("header");
  header->setFixedHeight(64);
  right->addWidget(header);
  auto top = row(header);
  top->setContentsMargins(24, 0, 24, 0);
  top->addWidget(glyph(0xe7fc, 20));
  top->addWidget(label("CHUNITHM MATE", "top"));
  top->addSpacing(5);
  top->addWidget(label(" / ", "caption"));
  sectionName = label("首页", "hint");
  top->addWidget(sectionName);
  top->addStretch();
  reset = button("放弃更改", [this] { discard(); });
  save = button("保存更改", [this] { saveAll(); }, 0xe74e, "primary");
  browse = button("选择目录", [this] { chooseRoot(); }, 0xe8b7);
  reload = button(
      "刷新",
      [this] {
        if (!dirty() || confirm("重新读取", "刷新将放弃所有未保存的更改。"))
          refresh();
      },
      0xe72c);
  top->addWidget(reset);
  top->addWidget(save);
  top->addWidget(browse);
  top->addWidget(reload);
  reload->setShortcut(QKeySequence::Refresh);
  save->setShortcut(QKeySequence::Save);
  scroll = new QScrollArea;
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);
  right->addWidget(scroll, 1);
  auto bar = box("footer");
  bar->setFixedHeight(33);
  outer->addWidget(bar);
  auto foot = row(bar, 0, 8);
  foot->setContentsMargins(18, 0, 21, 0);
  foot->addWidget(glyph(0xe8b7, 15));
  pathLabel = label({}, "muted");
  pathLabel->setMaximumWidth(285);
  foot->addWidget(pathLabel);
  foot->addSpacing(14);
  status = label({}, "muted");
  foot->addWidget(status, 1);
  footer = label({}, "muted");
  foot->addWidget(footer);
  applyTheme();
  updateStatus();
}

void Window::applyTheme() {
  const auto mode = themeMode->currentData().toString();
  bool dark = mode == "dark";
  if (mode == "system") {
    const auto system = QApplication::styleHints()->colorScheme();
    if (system == Qt::ColorScheme::Unknown) {
      QSettings preferences(
          "HKEY_CURRENT_"
          "USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personal"
          "ize",
          QSettings::NativeFormat);
      dark = !preferences.value("AppsUseLightTheme", 1).toBool();
    } else {
      dark = system == Qt::ColorScheme::Dark;
    }
  }
  const QPalette colors = themePalette(dark);
  QApplication::setPalette(colors);
  setStyleSheet(themeStyleSheet());
  setProperty("darkTheme", dark);

  // Recolor icons in place. Rebuilding a page would discard focus, pending
  // edits, resource selections and asynchronous scan progress.
  for (int i = 0; i < PageCount; ++i)
    nav[i]->setIcon(symbol(
        icons[i], 18,
        colors.color(i == page ? QPalette::Link : QPalette::PlaceholderText)));
  const int appearanceIcons[] = {0xe770, 0xe706, 0xe708};
  for (int i = 0; i < themeMode->count(); ++i)
    themeMode->setItemIcon(i, symbol(appearanceIcons[i], 15));
  for (auto* b : findChildren<QPushButton*>()) {
    const int code = b->property("symbolCode").toInt();
    if (code) b->setIcon(symbol(code, 16));
  }
  for (auto* l : findChildren<QLabel*>()) {
    if (l->property("glyphCode").isValid()) refreshGlyph(l);
  }
}

void Window::refresh() {
  if (loading.valid()) return;
  resultCapture.pause();
  captureError.clear();
  runtimeHost.unload();
  QPixmapCache::clear();
  data.reset();
  error.clear();
  gameNotFound = false;
  filtered.clear();
  selectedPhotos.clear();
  songPage = photoPage = 0;
  auto scan = [path = root, home = local](std::stop_token stop) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
      fail(L"无法初始化曲库读取组件");
    struct Com {
      ~Com() { CoUninitialize(); }
    } com;
    auto loaded = std::make_unique<Data>(path, stop);
    loaded->runtime = mods::Host::readSnapshot(
        home, loaded->game, loaded->app.valid(), stop);
    loaded->captureEnabled = preference(home / L"result-capture.txt") ==
                             utf8(loaded->game.root.wstring());
    return loaded;
  };
  try {
    loading.start(std::move(scan), [this] { finish(); });
  } catch (const std::exception& e) {
    resultCapture.stop();
    error = QString::fromUtf8(e.what());
  }
  navigate(page);
}
void Window::finish() {
  if (!loading.valid()) return;
  try {
    auto loaded = loading.get();
    runtimeHost.applySnapshot(loaded->game, loaded->catalog,
                              std::move(loaded->runtime));
    root = loaded->game.root;
    data = std::move(loaded);
    resultCapture.resume(data->game, data->captureEnabled);
  } catch (const GameNotFound& e) {
    gameNotFound = true;
    error = QString::fromUtf8(e.what());
  } catch (const std::exception& e) {
    error = QString::fromUtf8(e.what());
  }
  if (!data) resultCapture.stop();
  navigate(page);
  if (!notice.isEmpty()) {
    updateStatus(notice);
    notice.clear();
  }
}
void Window::updateStatus(QString text) {
  const bool changes = dirty();
  save->setVisible(changes);
  reset->setVisible(changes);
  browse->setVisible(!changes);
  reload->setVisible(!changes);
  browse->setEnabled(!loading.valid());
  reload->setEnabled(!loading.valid());
  auto path = q(root.wstring());
  pathLabel->setText(
      pathLabel->fontMetrics().elidedText(path, Qt::ElideMiddle, 280));
  pathLabel->setToolTip(path);
  if (text.isEmpty())
    text = changes           ? "有未保存的更改"
           : data            ? "已读取本地文件"
           : loading.valid() ? "正在读取…"
                             : "请选择游戏目录";
  status->setText(text);
  footer->setText(
      data ? QString("%1 首乐曲    ·    %2 个数据包    ·    %3 张截图")
                 .arg(number(data->catalog.songs.size()),
                      number(data->catalog.packs.size()),
                      number(data->catalog.photos.size()))
           : "");
}
void Window::navigate(Page p) {
  if (p < Home || p >= PageCount) return;
  if (p != Gallery) selectedPhotos.clear();
  page = p;
  sectionName->setText(pages[p]);
  for (int i = 0; i < PageCount; ++i) {
    nav[i]->setChecked(i == p);
    nav[i]->setIcon(symbol(
        icons[i], 18,
        QApplication::palette().color(i == p ? QPalette::Link
                                             : QPalette::PlaceholderText)));
    nav[i]->setEnabled(data != nullptr || i == Home || i == Scores);
  }
  if (auto old = scroll->takeWidget()) {
    old->hide();
    old->deleteLater();
  }
  auto body = box("page");
  content = column(body, 0, 16);
  content->setContentsMargins(24, 20, 24, 22);
  updateStatus();
  try {
    if (p == Scores) {
      scores();
    } else if (!data) {
      if (loading.valid()) {
        section("正在读取游戏目录", "正在检查本地文件并建立乐曲索引…");
        auto actions = row();
        auto progress = new QProgressBar;
        progress->setRange(0, 0);
        progress->setFixedHeight(5);
        actions->addWidget(progress, 1);
        actions->addWidget(button("取消读取", [this] {
          if (!loading.valid()) return;
          loading.cancel();
          resultCapture.stop();
          notice.clear();
          navigate(page);
        }, 0xe8bb));
        content->addLayout(actions);
      } else if (loading.state() == TaskState::Cancelled) {
        section("已取消读取", "点击右上角的「刷新」重新读取，或选择其他目录。");
      } else if (gameNotFound) {
        section("没找到游戏文件夹",
                "点击右上角的「选择目录」，选中游戏所在的文件夹。");
      } else {
        section("暂时无法打开游戏文件夹",
                "请检查游戏文件是否完整，然后点击右上角的「刷新」重试。");
        auto details = button("查看详情", [this] {
          QMessageBox::information(this, "读取详情", error);
        });
        content->addWidget(details, 0, Qt::AlignLeft);
      }
    } else
      switch (page) {
        case Home:
          home();
          break;
        case ModPage:
          mods();
          break;
        case Settings:
          settings();
          break;
        case Music:
          music();
          break;
        case Packages:
          packages();
          break;
        case Resources:
          resources();
          break;
        case Gallery:
          gallery();
          break;
        case History:
          history();
          break;
        case Scores:
        case PageCount:
          break;
      }
  } catch (const std::exception& e) {
    auto l = label(QString::fromUtf8(e.what()), "alert");
    l->setWordWrap(true);
    content->addWidget(l);
  }
  if (!data || (p != Music && p != Packages)) content->addStretch();
  scroll->setWidget(body);
}
void Window::section(QString title, QString hint, QString action, Action fn) {
  auto heading = row();
  auto titles = column(nullptr, 0, 4);
  titles->addWidget(label(title, "title"));
  auto l = label(hint, "hint");
  l->setWordWrap(true);
  titles->addWidget(l);
  heading->addLayout(titles, 1);
  if (fn) heading->addWidget(button(action, fn, 0xe8b7));
  content->addLayout(heading);
}
bool Window::dirty() const {
  return data &&
         (data->app.dirty() || data->daemon.dirty() || data->serverChanged() ||
          data->driver || data->game.ini.text != data->game.original);
}
bool Window::confirm(QString title, QString message) {
  QMessageBox box(QMessageBox::Question, title, message, QMessageBox::NoButton,
                  this);
  box.setTextFormat(Qt::PlainText);
  auto ok = box.addButton("确认", QMessageBox::AcceptRole);
  auto cancel = box.addButton("取消", QMessageBox::RejectRole);
  box.setDefaultButton(cancel);
  box.exec();
  return box.clickedButton() == ok;
}
void Window::recycle(QString title, QString message, size_t count,
                     const std::function<void(const MoveToTrash&)>& work) {
  runBatch(this, title, [&](Store::Progress progress) {
    if (FAILED(OleInitialize(nullptr))) fail(L"暂时无法打开回收站。");
    const auto uninitialize = qScopeGuard([] { OleUninitialize(); });
    size_t done = 0;
    work([&](const Path& path) {
      if (!moveToTrash(path)) return false;
      progress(++done, count);
      return true;
    });
  }, message, "只处理本次确认的内容。");
}
void Window::chooseRoot() {
  Path p = pickFolder(handle(), root);
  if (p.empty()) return;
  Path selected;
  try {
    selected = Game(p).root;
  } catch (const GameNotFound&) {
    throw;  // The standard button handler shows the folder selection hint.
  } catch (const std::exception& e) {
    QMessageBox box(QMessageBox::Warning, productName,
                    "暂时无法打开这个文件夹。请检查游戏文件是否完整，"
                    "或选择其他文件夹。",
                    QMessageBox::Ok, this);
    box.setDetailedText(QString::fromUtf8(e.what()));
    box.exec();
    return;
  }
  if (selected != root) {
    saveText(local / L"launcher.txt", "");
    launcher.clear();
    saveText(local / L"root.txt", utf8(selected));
    root = selected;
    query.clear();
    pack.clear();
    genre.clear();
    songLevel.clear();
  }
  refresh();
}
void Window::chooseLauncher() {
  auto p = pickLauncher(handle());
  if (p.empty()) return;
  saveText(local / L"launcher.txt", utf8(p));
  launcher = p;
  navigate(page);
  updateStatus("已保存启动项");
}
void Window::start() {
  if (!Ini{data->game.original}.server().ready()) {
    navigate(Settings);
    return;
  }
  if (dirty()) {
    updateStatus("启动前请先保存或放弃更改");
    return;
  }
  if (!fileExists(launcher)) {
    chooseLauncher();
    return;
  }
  runtimeHost.start(handle(), data->game, launcher);
  updateStatus(runtimeHost.profile().active()
                   ? "已发起模组启动，请在模组管理查看读取状态"
                   : "已打开所选的游戏启动项");
}
void Window::open(const Path& p) { openPath(handle(), p); }
void Window::home() {
  const auto& g = data->game;
  const auto& cat = data->catalog;
  bool ready = Ini{g.original}.server().ready(),
       selected = fileExists(launcher);
  const auto driver = driverStatus(g);
  bool hook = fileExists(g.bin / L"chusanhook.dll") &&
              fileExists(g.bin / L"chusanamhook.dll");
  bool valid = data->app.valid() && data->daemon.valid();
  section("运行概览", "查看本机游戏文件、机台配置和启动状态。", "打开游戏目录",
          [this] { open(root); });
  auto cards = row(nullptr, 0, 14);
  auto card = [&](int icon, const char* fg, const char* role, QString title,
                  QString value, QString hint, bool good, bool optional = false) {
    auto f = box();
    f->setMinimumHeight(108);
    auto h = row(f, 16, 12);
    auto logo = glyph(icon, 23, fg);
    logo->setFixedSize(42, 42);
    logo->setObjectName(role);
    h->addWidget(logo);
    auto col = column(nullptr, 0, 3);
    col->addWidget(label(title, "muted"));
    col->addWidget(label(value, "value"));
    col->addWidget(label(hint, "caption"));
    h->addLayout(col, 1);
    if (!optional)
      h->addWidget(
          glyph(good ? 0xe73e : 0xe7ba, 17, good ? "#10956c" : "#c27810"), 0,
          Qt::AlignTop);
    cards->addWidget(f, 1);
  };
  card(0xe950, "#6552b4", "gameGlyph", "游戏版本", q(g.version),
       "CHUNITHM MATE", valid);
  card(0xe943, "#3479b9", "hookGlyph", "Segatools",
       hook ? "已就绪" : "缺少组件", hook ? "配置与组件齐全" : "检查游戏目录",
       hook);
  card(0xe7fc, "#16836b", "driverGlyph", "控制器驱动", driver.text,
       driver.ready ? "驱动文件存在" : "可在机台设置中选择", driver.ready,
       !driver.configured);
  content->addLayout(cards);
  auto panel = box();
  auto l = column(panel);
  content->addWidget(panel);
  auto head = row(nullptr, 0, 12);
  head->setContentsMargins(18, 14, 18, 14);
  head->addWidget(glyph(0xe9d9, 22));
  head->addLayout(
      pair("系统健康度", "根据磁盘上的文件检查启动条件", "cardTitle"), 1);
  bool songsOk = !cat.songs.empty() && !cat.skipped;
  int total = hook + driver.ready + valid + songsOk + ready + selected;
  const int checks = driver.configured ? 6 : 5;
  auto score = QString("%1 / %2 项通过").arg(total).arg(checks);
  head->addWidget(pill(total == checks ? "全部通过" : score, total == checks));
  l->addLayout(head);
  l->addWidget(line());
  auto body = row(nullptr, 0, 0);
  l->addLayout(body);
  auto rows = column();
  rows->setContentsMargins(20, 3, 20, 3);
  body->addLayout(rows, 11);
  auto check = [&](QString title, QString value, bool ok, bool last = false) {
    auto h = row();
    h->setContentsMargins(0, 14, 0, 14);
    h->addWidget(glyph(ok ? 0xe73e : 0xe7ba, 17, ok ? "#11966a" : "#c27810"));
    h->addWidget(label(title, "bold"));
    h->addStretch();
    h->addWidget(label(value, "hint"));
    rows->addLayout(h, 1);
    if (!last) rows->addWidget(line());
  };
  check("游戏程序", valid ? "已匹配 2.50 版本" : "版本或文件异常", valid);
  check("乐曲数据",
        QString("%1 首乐曲  ·  %2 个数据包")
            .arg(number(cat.songs.size()), number(cat.packs.size())),
        songsOk);
  check("Segatools", hook ? "组件齐全" : "组件缺失", hook);
  if (driver.configured)
    check("控制器驱动", driver.ready ? "文件正常" : "请在机台设置中选择",
          driver.ready);
  check("服务器与机台号", ready ? "已配置" : "待配置", ready);
  check("桌面启动项", selected ? "已选择" : "未选择", selected, true);
  auto pane = box("launchPane");
  body->addWidget(pane, 8);
  auto launchBox = column(pane, 18, 10);
  auto ph = row();
  ph->addWidget(label("启动与状态", "cardTitle"));
  ph->addStretch();
  auto gear = button("", [this] { navigate(Settings); }, 0xe713, "flat");
  gear->setFixedSize(29, 26);
  gear->setToolTip("机台设置");
  ph->addWidget(gear);
  launchBox->addLayout(ph);
  auto go = button("", [this] { start(); }, 0, "launch");
  go->setFixedHeight(93);
  auto cardLayout = row(go, 17, 13);
  QString title = !ready ? "配置服务器" : !selected ? "选择启动项" : "启动游戏";
  go->setAccessibleName(title);
  auto texts = column(nullptr, 0, 3);
  auto big = label(title, "launchTitle");
  auto hint = label(!ready      ? "启动前先设置服务器与机台号"
                    : !selected ? "从桌面选择游戏快捷方式"
                    : runtimeHost.profile().active() ? "随本次启动加载判定偏移"
                                                     : "使用已保存的桌面启动项",
                    "launchHint");
  texts->addWidget(big);
  texts->addWidget(hint);
  cardLayout->addLayout(texts, 1);
  cardLayout->addWidget(
      glyph(ready && selected ? 0xe768 : 0xe72a, 29, "#ffffff"));
  for (auto child : go->findChildren<QLabel*>())
    child->setAttribute(Qt::WA_TransparentForMouseEvents);
  launchBox->addWidget(go);
  for (auto index : {ModPage, Settings, History}) {
    auto b = button(
        "  " + pages[index], [this, index] { navigate(index); }, icons[index],
        "quick");
    b->setFixedHeight(37);
    launchBox->addWidget(b);
  }
}
}  // namespace chu
