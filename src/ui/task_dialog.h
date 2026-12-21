#ifndef UNI_TOOL_SRC_UI_TASK_DIALOG_H_
#define UNI_TOOL_SRC_UI_TASK_DIALOG_H_

#include "core/core.h"
#include <QString>
class QWidget;

namespace chu::ui {
// Batch commits and restores share one modal progress view. Don't allow a
// second edit, a root switch or a close in the middle of a transaction.
void runBatch(QWidget* parent, const QString& title,
              std::function<void(Store::Progress)> work);
}  // namespace chu::ui

#endif  // UNI_TOOL_SRC_UI_TASK_DIALOG_H_
