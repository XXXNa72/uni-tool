#include "ui/widgets.h"
#include "features/unlock/unlock.h"
#include "ui/task_dialog.h"

namespace chu {
using namespace ui;
namespace {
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
  auto all = store.list();
  auto f = box();
  content->addWidget(f);
  auto l = column(f);
  auto head =
      cardTitle(l, "本机备份", 0xe81c, QString("共 %1 份").arg(all.size()));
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
  for (auto& b : all) {
    auto h = row();
    h->setContentsMargins(16, 14, 16, 14);
    h->addLayout(pair(q(b.title) + "    " + q(b.time), names(b)), 1);
    h->addWidget(label(q(b.version), "hint"));
    h->addWidget(button("查看文件", [this, p = b.folder] { open(p); }));
    h->addWidget(button("恢复", [this, b] { restore(b); }, 0xe7a7));
    l->addLayout(h);
    if (&b != &all.back()) l->addWidget(line());
  }
}
}  // namespace chu
