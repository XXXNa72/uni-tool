#ifndef UNI_TOOL_SRC_UI_TASK_DIALOG_H_
#define UNI_TOOL_SRC_UI_TASK_DIALOG_H_

#include "core/core.h"
#include <QString>
class QWidget;

namespace chu::ui {
// Don't allow a second edit, a root switch or a close during a batch.
void runBatch(QWidget* parent, const QString& title,
              std::function<void(Store::Progress)> work,
              const QString& message = "正在检查文件并创建备份，完成后将自动校验。",
              const QString& hint = "请保持游戏关闭，等待操作完成。");
}  // namespace chu::ui

#endif  // UNI_TOOL_SRC_UI_TASK_DIALOG_H_
