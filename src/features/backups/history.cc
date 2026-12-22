#include "ui/widgets.h"
#include "features/unlock/unlock.h"
#include "ui/task_dialog.h"
#include <QCheckBox>
#include <QFile>
#include <QScopeGuard>

namespace chu {
using namespace ui;
namespace {
struct BackupRows {
  std::vector<Backup> items;
  std::vector<QCheckBox*> checks;
};
QString sizeText(uintmax_t bytes) {
  return QLocale(QLocale::English).formattedDataSize(qint64(bytes), 1);
}

QString names(const Backup& b) {
  QStringList result;
  size_t resources = 0;
  for (const auto& i : b.files) {
    if (unlock::isKey(i.name))
      ++resources;
    else
      result << q(i.name);
  }
  if (resources) result << QString("%1 份资源文件").arg(number(resources));
  if (b.skippedLegacyTiming) result << "已跳过旧版判定配置";
  return result.join("    ·    ");
}
}  // namespace
void Window::restore(Backup b) {
  if (dirty()) fail(L"请先保存或放弃更改。");
  if (!confirm("恢复备份", q(b.time) + "\n" + names(b) +
                               "\n\n恢复前会自动备份目前的文件。"))
    return;
  Store store(local, data->game);
  if (b.files.size() > 10)
    runBatch(this, "恢复备份",
             [&](Store::Progress progress) { store.restore(b, progress); });
  else
    store.restore(b);
  notice = "已完成备份恢复";
  refresh();
}
void Window::history() {
  Store store(local, data->game);
  section("备份与恢复", "每次保存或恢复前，自动备份即将改动的文件。",
          "打开备份目录", [this, p = store.folder] {
            fs::create_directories(p);
            open(p);
          });
  auto rows = std::make_shared<BackupRows>();
  rows->items = store.list();
  auto& all = rows->items;
  auto f = box();
  content->addWidget(f);
  auto l = column(f);
  auto head = cardTitle(l, "本机备份", 0xe81c);
  auto summary = label({}, "muted");
  head->addWidget(summary);
  auto clean = button("清理备份", [this, rows] {
    std::vector<Backup> selected;
    uintmax_t bytes = 0;
    for (size_t i = 0; i < rows->items.size(); ++i) {
      if (!rows->checks[i]->isChecked()) continue;
      selected.push_back(rows->items[i]);
      bytes += selected.back().cleanupBytes.value();
    }
    if (selected.empty()) return;
    const auto count = number(selected.size());
    auto prompt = QString("将选中的 %1 份备份移到回收站？共 %2。")
                      .arg(count, sizeText(bytes));
    if (selected.size() == 1)
      prompt += "\n\n" + q(selected.front().title) + "    " +
                q(selected.front().time);
    if (!confirm("清理备份", prompt + "\n\n游戏文件不会改变。需要找回时，请从回收站还原备份文件夹。"))
      return;

    const Store current(local, data->game);
    size_t moved = 0;
    try {
      runBatch(this, "清理备份", [&](Store::Progress progress) {
        if (FAILED(OleInitialize(nullptr))) fail(L"暂时无法打开回收站。");
        const auto uninitialize = qScopeGuard([] { OleUninitialize(); });
        size_t done = 0;
        moved = current.recycle(selected, [&](const Path& path) {
          if (!QFile::moveToTrash(q(path.wstring()))) return false;
          progress(++done, selected.size());
          return true;
        });
      }, "正在检查所选备份并移到回收站。", "只处理已勾选的备份文件夹。");
    } catch (...) {
      navigate(History);
      throw;
    }
    navigate(History);
    updateStatus(QString("已将 %1 份备份移到回收站").arg(number(moved)));
    if (moved != selected.size())
      QMessageBox::warning(this, "清理未完成",
          QString("已移到回收站 %1 份，还有 %2 份未清理。请检查文件是否被占用，或回收站是否可用。")
              .arg(number(moved), number(selected.size() - moved)));
  }, 0xe74d);
  clean->setEnabled(false);
  clean->setToolTip("勾选要清理的备份，确认后移到回收站。");
  head->addWidget(clean);
  head->addWidget(button(
      "新建备份",
      [this] {
        if (dirty()) fail(L"请先保存或放弃更改。");
        Store(local, data->game).capture();
        navigate(History);
        updateStatus("已创建手动备份");
      },
      0xe710, "primary"));
  if (all.empty()) {
    auto empty =
        label("点击「新建备份」可保存机台配置和两个程序文件。", "hint");
    empty->setAlignment(Qt::AlignCenter);
    empty->setMinimumHeight(150);
    l->addWidget(empty);
  }
  auto sync = [rows, clean, summary] {
    size_t count = 0;
    uintmax_t bytes = 0, total = 0;
    bool complete = true;
    for (size_t i = 0; i < rows->items.size(); ++i) {
      const auto size = rows->items[i].cleanupBytes;
      if (!size) complete = false;
      total += size.value_or(0);
      if (!rows->checks[i]->isChecked()) continue;
      ++count;
      bytes += size.value_or(0);
    }
    auto text = count ? QString("已选 %1 份").arg(number(count))
                      : QString("共 %1 份").arg(number(rows->items.size()));
    if (count || (complete && total))
      text += "    ·    " + sizeText(count ? bytes : total);
    summary->setText(text);
    clean->setEnabled(count != 0);
  };
  for (size_t i = 0; i < all.size(); ++i) {
    const auto& b = all[i];
    auto h = row();
    h->setContentsMargins(16, 14, 16, 14);
    auto check = new QCheckBox;
    check->setObjectName("backupSelection");
    check->setAccessibleName("选择备份 " + q(b.title) + " " + q(b.time));
    check->setEnabled(b.cleanupBytes.has_value());
    check->setToolTip(b.cleanupBytes ? "选中后可清理这份备份"
                                     : "备份不完整或包含其他文件，请先查看文件。");
    rows->checks.push_back(check);
    connect(check, &QCheckBox::toggled, f, sync);
    h->addWidget(check);
    auto details = column(nullptr, 0, 3);
    details->addWidget(label(q(b.title) + "    " + q(b.time), "bold"));
    auto files = label(names(b), "muted");
    files->setWordWrap(true);
    details->addWidget(files);
    h->addLayout(details, 1);
    h->addWidget(label(b.cleanupBytes ? sizeText(*b.cleanupBytes) : "—", "hint"));
    h->addWidget(label(q(b.version), "hint"));
    h->addWidget(button("查看文件", [this, p = b.folder] { open(p); }));
    h->addWidget(button("恢复", [this, rows, i] { restore(rows->items[i]); },
                        0xe7a7));
    l->addLayout(h);
    if (&b != &all.back()) l->addWidget(line());
  }
  sync();
}
}  // namespace chu
