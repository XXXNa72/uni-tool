#include "features/unlock/unlock.h"
#include "ui/task_dialog.h"
#include "ui/widgets.h"
#include <QSignalBlocker>
#include <QDialog>
#include <QGridLayout>
#include <QListView>
#include <QProgressBar>
#include <QSortFilterProxyModel>
#include <QStringListModel>
#include <QThreadPool>
#include <atomic>

namespace chu {
using namespace ui;
namespace {
constexpr int icons[] = {0xe8d6, 0xe787, 0xe77b, 0xe8d4, 0xe7b8,
                         0xe735, 0xe707, 0xe767, 0xe7f4};

bool previewBatch(QWidget* parent, const std::vector<unlock::Entry>& selected,
                  bool open) {
  QDialog dialog(parent);
  dialog.setWindowTitle(open ? "预览解锁" : "预览重新锁定");
  dialog.setObjectName("resourcePreview");
  dialog.resize(540, 470);
  auto layout = column(&dialog, 20, 12);
  auto action = open ? QString("解锁") : QString("重新锁定");
  layout->addWidget(
      label(QString("将%1 %2 份资源文件").arg(action, number(selected.size())),
            "cardTitle"));
  auto hint =
      label(open ? "将先备份原文件。需要撤销时，请到「备份与恢复」还原。"
                 : "重新锁定会包含原本已开放的扩展资源，跳过 "
                   "A000。要撤销上次操作，请恢复备份。",
            "hint");
  hint->setWordWrap(true);
  layout->addWidget(hint);
  auto filter = new QLineEdit;
  filter->setClearButtonEnabled(true);
  filter->setPlaceholderText("按数据包、资源类型或编号筛选预览");
  layout->addWidget(filter);
  QStringList items;
  for (const auto& entry : selected) {
    const auto& rule = unlock::rules()[entry.kind];
    const auto id = q(entry.key).section('_', -1).section('.', 0, 0);
    items << QString("%1     %2    %3      %4.xml")
                 .arg(q(entry.pack), q(rule.label), id, q(rule.type));
  }
  auto list = new QListView;
  list->setUniformItemSizes(true);
  list->setEditTriggers(QAbstractItemView::NoEditTriggers);
  list->setStyleSheet(
      "QListView {background:palette(base);border:1px solid "
      "palette(mid);border-radius:7px;}"
      "QListView::item {padding:5px 10px;}"
      "QListView::item:selected "
      "{background:palette(highlight);color:palette(highlighted-text);}");
  auto proxy = new QSortFilterProxyModel(list);
  proxy->setSourceModel(new QStringListModel(items, proxy));
  proxy->setFilterCaseSensitivity(Qt::CaseInsensitive);
  QObject::connect(filter, &QLineEdit::textChanged, proxy,
                   &QSortFilterProxyModel::setFilterFixedString);
  list->setModel(proxy);
  layout->addWidget(list, 1);
  auto actions = row();
  auto help = label("筛选仅用于查看清单", "muted");
  actions->addWidget(help, 1);
  actions->addWidget(button("取消", [&] { dialog.reject(); }));
  auto apply = button(
      QString("备份并%1 (%2)").arg(action, number(selected.size())),
      [&] { dialog.accept(); }, 0, "primary");
  apply->setAutoDefault(false);
  apply->setAccessibleName("确认批量变更");
  actions->addWidget(apply);
  layout->addLayout(actions);
  return dialog.exec() == QDialog::Accepted;
}

class ResourcePanel final : public QFrame {
  struct Category {
    Toggle* toggle;
    QProgressBar* bar;
    QLabel *opened, *locked, *skipped, *pending;
  };
  struct Scan {
    std::stop_source stop;
    std::atomic<size_t> done{0}, total{0};
  };
  const Game game;
  const Path local;
  const std::function<void(QString)> report;
  std::vector<Category> categories;
  unlock::Inventory inventory;
  QComboBox *pack = new FilterBox, *mode = new FilterBox;
  QPushButton *all, *apply, *rescan;
  QLabel *message = label({}, "muted"), *summary = label({}, "bold");
  QTimer timer;
  std::shared_ptr<Scan> scan;
  std::future<unlock::Inventory> result;
  bool opening() const { return mode->currentIndex() == 0; }
  bool matches(const unlock::Entry& e, const W& scope) const {
    return (scope.empty() || e.pack == scope) && e.open != opening() &&
           (opening() || e.pack != L"A000");
  }
  void resetSelection() {
    for (auto& c : categories) {
      QSignalBlocker blocked(c.toggle);
      c.toggle->setChecked(false);
    }
  }
  void updateSelection() {
    if (result.valid()) return;
    const W scope = pack->currentData().toString().toStdWString();
    struct Counts {
      size_t open = 0, closed = 0, pending = 0;
    };
    std::array<Counts, std::size(icons)> counts{};
    for (const auto& entry : inventory.entries) {
      if (!scope.empty() && entry.pack != scope) continue;
      auto& n = counts[entry.kind];
      ++(entry.open ? n.open : n.closed);
      if (matches(entry, scope)) ++n.pending;
    }
    const auto& skipped =
        scope.empty() ? inventory.skipped : inventory.skippedByPack[scope];
    size_t chosen = 0, available = 0, total = 0, edits = 0, ignored = 0;
    for (size_t i = 0; i < categories.size(); ++i) {
      auto& c = categories[i];
      const auto& n = counts[i];
      const size_t size = n.open + n.closed;
      total += size + skipped[i];
      ignored += skipped[i];
      c.bar->setValue(size ? int(1000 * n.open / size) : 0);
      c.bar->setToolTip(
          QString("已解锁 %1 / %2").arg(number(n.open), number(size)));
      c.opened->setText(number(n.open));
      c.locked->setText(number(n.closed));
      c.skipped->setText(number(skipped[i]));
      c.toggle->setEnabled(n.pending != 0);
      available += n.pending != 0;
      bool selected = n.pending && c.toggle->isChecked();
      if (selected) {
        ++chosen;
        edits += n.pending;
      }
      c.pending->setText(selected ? number(n.pending) : "—");
    }
    all->setEnabled(available != 0);
    all->setText(chosen && chosen == available ? "清空选择" : "全选可改项");
    apply->setEnabled(edits != 0);
    apply->setText(opening() ? "预览解锁" : "预览重新锁定");
    summary->setText(
        QString("已选 %1 类  ·  将修改 %2 份").arg(chosen).arg(number(edits)));
    message->setText(
        QString("共 %1 份  ·  跳过 %2 份").arg(number(total), number(ignored)) +
        (opening()
             ? (available ? "  ·  只修改未解锁的资源" : "  ·  暂无可解锁项")
             : "  ·  重新锁定跳过 A000，撤销操作请恢复备份"));
  }
  void startScan() {
    resetSelection();
    for (auto& c : categories) {
      c.toggle->setEnabled(false);
      c.bar->setValue(0);
      for (auto* value : {c.opened, c.locked, c.skipped, c.pending})
        value->setText("—");
    }
    for (auto* b : {all, apply, rescan}) b->setEnabled(false);
    pack->setEnabled(false);
    mode->setEnabled(false);
    message->setText("正在读取本地资源…");
    summary->clear();
    scan = std::make_shared<Scan>();
    // A page can be replaced while a scan is pending. The worker never owns a
    // widget.
    auto task = std::make_shared<std::packaged_task<unlock::Inventory()>>(
        [g = game, state = scan] {
          auto progress = [state](size_t done, size_t total) {
            state->total = total;
            state->done = done;
          };
          return unlock::scan(g, {}, progress, state->stop.get_token());
        });
    result = task->get_future();
    QThreadPool::globalInstance()->start([task] { (*task)(); });
    timer.start(65);
  }
  void poll() {
    if (result.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
      if (scan->total)
        message->setText(QString("正在扫描  %1 / %2")
                             .arg(number(scan->done), number(scan->total)));
      return;
    }
    timer.stop();
    rescan->setEnabled(true);
    try {
      inventory = result.get();
      pack->setEnabled(true);
      mode->setEnabled(true);
      updateSelection();
    } catch (const std::exception& e) {
      message->setText(QString::fromUtf8(e.what()));
    }
  }
  void submit() {
    const auto scope = pack->currentData().toString().toStdWString();
    std::vector<unlock::Entry> selected;
    for (const auto& e : inventory.entries)
      if (categories[e.kind].toggle->isChecked() && matches(e, scope))
        selected.push_back(e);
    const bool open = opening();
    if (selected.empty() || !previewBatch(this, selected, open)) return;
    if (running()) fail(L"请先退出游戏，再应用资源更改。");
    const W title = open ? L"资源解锁" : L"资源重新锁定";
    runBatch(this, q(title), [&](Store::Progress progress) {
      auto changes = unlock::plan(game, selected, open);
      Store(local, game).apply(title, std::move(changes), false, progress);
    });
    startScan();
    summary->setText(
        QString("已修改并备份 %1 份").arg(number(selected.size())));
    report(QString("已修改并备份 %1 份资源文件").arg(number(selected.size())));
  }

 public:
  ResourcePanel(const Data& data, Path settings,
                std::function<void(QString)> notify)
      : game(data.game), local(std::move(settings)), report(std::move(notify)) {
    setObjectName("card");
    auto layout = column(this);
    auto toolbar = row(nullptr, 0, 10);
    toolbar->setContentsMargins(16, 12, 16, 12);
    pack->setObjectName("resourcePack");
    pack->setAccessibleName("数据包");
    pack->addItem("全部数据包", "");
    for (const auto& p : data.catalog.packs)
      pack->addItem(q(p.name) + (p.folder == game.base ? "  基础数据" : ""),
                    q(p.name).toUpper());
    pack->setMinimumWidth(155);
    mode->setObjectName("resourceMode");
    mode->setAccessibleName("操作");
    mode->addItems({"解锁", "重新锁定"});
    mode->setMinimumWidth(123);
    toolbar->addWidget(label("数据包", "bold"));
    toolbar->addWidget(pack);
    toolbar->addSpacing(6);
    toolbar->addWidget(label("操作", "bold"));
    toolbar->addWidget(mode);
    toolbar->addStretch();
    rescan = button("重新扫描", [this] { startScan(); }, 0xe72c);
    toolbar->addWidget(rescan);
    layout->addLayout(toolbar);
    layout->addWidget(line());
    auto grid = new QGridLayout;
    grid->setContentsMargins(16, 4, 16, 4);
    grid->setVerticalSpacing(0);
    grid->setHorizontalSpacing(12);
    grid->setColumnStretch(2, 1);
    auto headings = QStringList{"资源类型", "解锁比例", "已解锁", "未解锁",
                                "跳过",     "将修改",   "选择"};
    for (int i = 0; i < headings.size(); ++i) {
      auto text = label(headings[i], "muted");
      text->setFixedHeight(34);
      if (i >= 2)
        text->setAlignment(Qt::AlignVCenter |
                           (i == 6 ? Qt::AlignCenter : Qt::AlignRight));
      grid->addWidget(text, 0, i == 0 ? 0 : i + 1, 1, i == 0 ? 2 : 1);
    }
    for (int j = 3; j <= 6; ++j) grid->setColumnMinimumWidth(j, 66);
    for (size_t i = 0; i < unlock::rules().size(); ++i) {
      const auto& rule = unlock::rules()[i];
      const int r = int(i) * 2 + 1;
      grid->addWidget(line(), r, 0, 1, 8);
      grid->addWidget(glyph(icons[i], 17), r + 1, 0);
      auto name = label(q(rule.label), "bold");
      name->setMinimumWidth(76);
      // Let each row shrink towards its 24 px switch on short displays.
      grid->addItem(
          new QSpacerItem(0, 37, QSizePolicy::Fixed, QSizePolicy::Preferred),
          r + 1, 0);
      name->setToolTip(q(rule.type) + ".xml  ·  " + q(rule.tag));
      grid->addWidget(name, r + 1, 1);
      auto bar = new QProgressBar;
      bar->setRange(0, 1000);
      bar->setFixedHeight(6);
      bar->setTextVisible(false);
      bar->setStyleSheet(
          "QProgressBar "
          "{background:palette(alternate-base);border:none;border-radius:3px;}"
          "QProgressBar::chunk {background:#36a585;border-radius:3px;}");
      grid->addWidget(bar, r + 1, 2);
      auto value = [&](int col, const char* role) {
        auto v = label("—", role);
        v->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        grid->addWidget(v, r + 1, col);
        return v;
      };
      auto toggle =
          new Toggle(q(rule.label), false, [this](bool) { updateSelection(); });
      toggle->setObjectName("resource" + q(rule.type));
      grid->addWidget(toggle, r + 1, 7, Qt::AlignCenter);
      categories.push_back({toggle, bar, value(3, "text"), value(4, "text"),
                            value(5, "muted"), value(6, "bold")});
    }
    layout->addLayout(grid);
    layout->addWidget(line());
    auto footer = row(nullptr, 0, 12);
    footer->setContentsMargins(16, 12, 16, 13);
    auto desc = column(nullptr, 0, 3);
    desc->addWidget(summary);
    message->setWordWrap(true);
    message->setToolTip(
        "没有对应字段、格式异常、链接或无法读取的文件会被跳过。");
    desc->addWidget(message);
    footer->addLayout(desc, 1);
    all = button("全选可改项", [this] {
      const bool on = std::any_of(
          categories.begin(), categories.end(), [](const Category& c) {
            return c.toggle->isEnabled() && !c.toggle->isChecked();
          });
      for (auto& c : categories) {
        QSignalBlocker blocked(c.toggle);
        c.toggle->setChecked(on && c.toggle->isEnabled());
      }
      updateSelection();
    });
    all->setObjectName("resourceSelectAll");
    apply = button("预览解锁", [this] { submit(); }, 0xe785, "primary");
    apply->setObjectName("resourceApply");
    footer->addWidget(all);
    footer->addWidget(apply);
    layout->addLayout(footer);
    for (auto* combo : {pack, mode})
      connect(combo, &QComboBox::currentIndexChanged, this, [this] {
        resetSelection();
        updateSelection();
      });
    connect(&timer, &QTimer::timeout, this, [this] { poll(); });
    startScan();
  }
  ~ResourcePanel() override { scan->stop.request_stop(); }
};
}  // namespace

void Window::resources() {
  section("资源解锁",
          "选择要修改的本地资源。确认前可预览文件清单，保存时自动备份。");
  content->addWidget(new ResourcePanel(
      *data, local, [this](const QString& msg) { updateStatus(msg); }));
}
}  // namespace chu
