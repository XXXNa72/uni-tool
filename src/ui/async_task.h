#ifndef UNI_TOOL_SRC_UI_ASYNC_TASK_H_
#define UNI_TOOL_SRC_UI_ASYNC_TASK_H_

#include <QObject>
#include <functional>
#include <future>
#include <memory>
#include <stop_token>
#include <thread>
#include <type_traits>
#include <utility>

namespace chu::ui {
enum class TaskState { Idle, Running, Completed, Cancelled, Failed };
enum class Execution { Thread, Pool };
using TaskProgress = std::function<void(size_t, size_t)>;
// Call after the windows have gone away and before destroying QApplication.
void drainTasks();

// Each run has a separate delivery channel. Only the receiver thread owns
// callbacks and consumes results. Workers own their inputs, never a widget.
class TaskChannel;
class TaskBase : public QObject {
 public:
  TaskState state() const { return state_; }

 protected:
  void launch(std::function<TaskState(std::stop_token, TaskProgress)> work,
              std::function<void()> done, TaskProgress progress, Execution mode);
  void release(TaskState next);
  ~TaskBase() override;

 private:
  std::shared_ptr<TaskChannel> channel_;
  std::jthread worker_;
  std::stop_source poolStop_{std::nostopstate};
  TaskState state_ = TaskState::Idle;
};

// Start, cancel and consume on the owning thread. Cancellation immediately
// invalidates the result and pending callbacks. An outstanding I/O operation
// may finish later, so a background function must not borrow UI-owned data.
template <class T>
class AsyncTask final : public TaskBase {
 public:
  bool valid() const { return result_.valid(); }
  void wait() const { result_.wait(); }
  void cancel() {
    if (!valid()) return;
    release(TaskState::Cancelled);
    result_ = {};
  }

  template <class Work>
  void start(Work work, std::function<void()> done,
             TaskProgress progress = {}, Execution mode = Execution::Thread) {
    cancel();
    // Qt 6.5 accepts copyable callbacks. Keep even move-only work in one job.
    struct Job {
      Work fn;
      std::promise<T> promise;
    };
    try {
      auto job = std::make_shared<Job>(Job{std::move(work), {}});
      result_ = job->promise.get_future();
      auto run = [job](std::stop_token stop, TaskProgress report) {
        auto invoke = [&]() -> T {
          if constexpr (std::is_invocable_v<Work&, std::stop_token, TaskProgress>)
            return job->fn(stop, std::move(report));
          else
            return job->fn(stop);
        };
        try {
          if constexpr (std::is_void_v<T>) {
            invoke();
            job->promise.set_value();
          } else {
            job->promise.set_value(invoke());
          }
          return TaskState::Completed;
        } catch (...) {
          job->promise.set_exception(std::current_exception());
          return TaskState::Failed;
        }
      };
      launch(std::move(run), std::move(done), std::move(progress), mode);
    } catch (...) {
      release(TaskState::Failed);
      result_ = {};
      throw;
    }
  }

  // UI consumers call get() from done(), after the result has been published.
  T get() {
    if (!valid()) throw std::future_error(std::future_errc::no_state);
    try {
      if constexpr (std::is_void_v<T>) {
        result_.get();
        release(TaskState::Completed);
      } else {
        auto value = result_.get();
        release(TaskState::Completed);
        return value;
      }
    } catch (...) {
      release(TaskState::Failed);
      throw;
    }
  }

 private:
  std::future<T> result_;
};
}  // namespace chu::ui

#endif  // UNI_TOOL_SRC_UI_ASYNC_TASK_H_
