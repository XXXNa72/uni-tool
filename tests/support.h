#ifndef UNI_TOOL_TESTS_SUPPORT_H_
#define UNI_TOOL_TESTS_SUPPORT_H_

#include "core/core.h"
#include <stdexcept>

class QString;
class QWidget;
namespace chu {
struct Data;
class Window;
void testResources(const Path& work);
}  // namespace chu

namespace chu::tests {
inline int passed = 0;
inline void check(bool ok, const char* msg) {
  if (!ok) throw std::runtime_error(msg);
  ++passed;
}
template <typename F>
void rejects(F f, const char* msg) {
  bool failed = false;
  try {
    f();
  } catch (const std::exception&) {
    failed = true;
  }
  check(failed, msg);
}

void settle();
void iniTests();
void musicKeyTests();
void constantTests();
void resultTests();
void rinTests();
void galleryTests();
void screenshotDeleteTests();
void backupCleanupTests();
void startupTests();
void taskPageTests();
void trayTests();
void songLevelTests();
void driverPickerTests();
void chartTests();
void integration(const Path& root);

void render(Window& w, const Path& folder);
void verifyPreview(QWidget* parent, const Song& sample, int difficulty,
                   int position, QString prefix);
void verifyButtons(const Path& work, const Path& bin,
                   const std::map<W, S>& hashes);
void runtimeTests(const Game& live, const Path& work, const Path& bin);
void audioTests(const Data& live, const Game& copy, const Path& work);
}  // namespace chu::tests

#endif  // UNI_TOOL_TESTS_SUPPORT_H_
