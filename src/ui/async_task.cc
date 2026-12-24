#include "ui/async_task.h"
#include <QCoreApplication>
#include <QThreadPool>
#include <mutex>

namespace chu::ui {
namespace {
// Keep joins for cancelled I/O off both the GUI and the resource scan pool.
QThreadPool& joinPool() {
  static auto* pool = [] {
    auto* threads = new QThreadPool(QCoreApplication::instance());
    threads->setMaxThreadCount(1);
    return threads;
  }();
  return *pool;
}
}  // namespace

void drainTasks() {
  QThreadPool::globalInstance()->waitForDone();
  joinPool().waitForDone();
}

// A worker may still be reading when the page disappears. Serialize posting
// with disconnection, and recheck before delivering previously posted calls.
class TaskChannel : public std::enable_shared_from_this<TaskChannel> {
 public:
  TaskChannel(QObject* receiver, std::function<void(TaskState)> done,
              TaskProgress progress)
      : receiver_(receiver), done_(std::move(done)),
        progress_(std::move(progress)) {}

  void disconnect() {
    {
      std::lock_guard lock(mutex_);
      receiver_ = nullptr;
    }
    // Release captures on the UI thread, outside the lock.
    done_ = {};
    progress_ = {};
  }

  void finish(TaskState state) {
    std::lock_guard lock(mutex_);
    if (!receiver_) return;
    QMetaObject::invokeMethod(receiver_, [self = shared_from_this(), state] {
      if (auto done = std::move(self->done_)) done(state);
    }, Qt::QueuedConnection);
  }

  void report(size_t value, size_t total) {
    std::lock_guard lock(mutex_);
    if (!receiver_) return;
    value_ = value;
    total_ = total;
    if (queued_) return;
    queued_ = true;
    QMetaObject::invokeMethod(receiver_, [self = shared_from_this()] {
      size_t value, total;
      {
        std::lock_guard lock(self->mutex_);
        self->queued_ = false;
        value = self->value_;
        total = self->total_;
      }
      if (auto progress = self->progress_) progress(value, total);
    }, Qt::QueuedConnection);
  }

 private:
  std::mutex mutex_;
  QObject* receiver_;
  std::function<void(TaskState)> done_;
  TaskProgress progress_;
  size_t value_ = 0, total_ = 0;
  bool queued_ = false;
};

void TaskBase::launch(std::function<TaskState(std::stop_token, TaskProgress)> work,
                      std::function<void()> done, TaskProgress progress,
                      Execution mode) {
  auto notify = [this, done = std::move(done)](TaskState state) {
    state_ = state;
    if (done) done();
  };
  channel_ = std::make_shared<TaskChannel>(this, std::move(notify),
                                           std::move(progress));
  state_ = TaskState::Running;
  auto run = [channel = channel_, work = std::move(work)](std::stop_token stop) {
    auto report = [channel](size_t n, size_t total) { channel->report(n, total); };
    channel->finish(work(stop, std::move(report)));
  };
  if (mode == Execution::Pool) {
    poolStop_ = std::stop_source{};
    QThreadPool::globalInstance()->start(
        [run = std::move(run), token = poolStop_.get_token()] { run(token); });
  } else {
    worker_ = std::jthread(std::move(run));
  }
}

void TaskBase::release(TaskState next) {
  state_ = next;
  if (!channel_) return;
  channel_->disconnect();
  channel_.reset();
  if (next == TaskState::Cancelled) {
    poolStop_.request_stop();
    worker_.request_stop();
  }
  poolStop_ = std::stop_source{std::nostopstate};
  if (worker_.joinable()) {
    try {
      auto thread = std::make_shared<std::jthread>(std::move(worker_));
      joinPool().start([thread] { thread->join(); });
    } catch (...) {
      // If scheduling fails, the local jthread still owns the join.
      if (worker_.joinable()) worker_.join();
    }
  }
}

TaskBase::~TaskBase() { release(TaskState::Cancelled); }
}  // namespace chu::ui
