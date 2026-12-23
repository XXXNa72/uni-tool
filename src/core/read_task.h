#ifndef UNI_TOOL_SRC_CORE_READ_TASK_H_
#define UNI_TOOL_SRC_CORE_READ_TASK_H_

#include <future>
#include <thread>
#include <type_traits>
#include <utility>

namespace chu {
// The owner stops and joins the worker on teardown. The GUI polls only the
// future, which also transports any exception raised by the reader.
template <class Read>
auto startRead(std::jthread& worker, Read read) {
  using Result = std::invoke_result_t<Read&, std::stop_token>;
  std::packaged_task<Result(std::stop_token)> task(std::move(read));
  auto result = task.get_future();
  worker = std::jthread(std::move(task));
  return result;
}
}  // namespace chu

#endif  // UNI_TOOL_SRC_CORE_READ_TASK_H_
