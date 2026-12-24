#include "ui/task_dialog.h"
#include "ui/async_task.h"
#include "ui/widgets.h"
#include <QDialog>
#include <QProgressBar>
#include <QScopeGuard>

namespace chu::ui {
void runBatch(QWidget* parent, const QString& title,
              std::function<void(Store::Progress)> work,
              const QString& message, const QString& hint) {
  struct ProgressDialog final : QDialog {
    using QDialog::QDialog;
    void reject() override {}
    void closeEvent(QCloseEvent* e) override { e->ignore(); }
  } dialog(parent, Qt::Dialog | Qt::CustomizeWindowHint | Qt::WindowTitleHint);
  dialog.setFixedWidth(410);
  dialog.setWindowTitle(title);
  auto layout = column(&dialog, 22, 14);
  layout->addWidget(label(message, "bold"));
  auto bar = new QProgressBar;
  bar->setRange(0, 0);
  layout->addWidget(bar);
  layout->addWidget(label(hint, "muted"));
  AsyncTask<void> job;
  job.start(
      [work = std::move(work)](std::stop_token, Store::Progress progress) {
        work(std::move(progress));
      },
      [&dialog] { dialog.accept(); },
      [bar](size_t done, size_t total) {
        if (!total) return;
        bar->setRange(0, 100);
        bar->setValue(int(100 * done / total));
      });
  // A write may reference its caller's stack. Even if the modal loop exits
  // early, keep those references alive through verification and rollback.
  const auto finishWrite = qScopeGuard([&] {
    if (job.valid()) job.wait();
  });
  dialog.exec();
  job.get();
}
}  // namespace chu::ui
