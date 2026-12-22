#include "ui/task_dialog.h"
#include "ui/widgets.h"
#include <QDialog>
#include <QProgressBar>
#include <atomic>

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
  std::atomic<int> percent{-1};
  auto job = std::async(std::launch::async, [&] {
    work([&](size_t done, size_t total) {
      if (total)
        percent.store(int(100 * done / total), std::memory_order_relaxed);
    });
  });
  QTimer poll;
  QObject::connect(&poll, &QTimer::timeout, &dialog, [&] {
    const int value = percent.load(std::memory_order_relaxed);
    if (value >= 0) {
      bar->setRange(0, 100);
      bar->setValue(value);
    }
    if (job.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
      dialog.accept();
  });
  poll.start(60);
  dialog.exec();
  job.get();
}
}  // namespace chu::ui
