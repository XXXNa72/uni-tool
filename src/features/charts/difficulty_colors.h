#ifndef UNI_TOOL_SRC_FEATURES_CHARTS_DIFFICULTY_COLORS_H_
#define UNI_TOOL_SRC_FEATURES_CHARTS_DIFFICULTY_COLORS_H_

#include "ui/theme.h"

namespace chu {
// Keep the six in-game difficulty hues legible on both card backgrounds.
inline const char* difficultyInk(int index) {
  static constexpr const char* light[] = {"#15744b", "#975c0c", "#c33245",
                                          "#7543b8", "#38445a", "#15748c"};
  static constexpr const char* dark[] = {"#66dfa5", "#ffbf62", "#ff8590",
                                         "#c79cfc", "#dbe4f5", "#69d5ed"};
  return isDarkTheme() ? dark[index] : light[index];
}
}  // namespace chu

#endif  // UNI_TOOL_SRC_FEATURES_CHARTS_DIFFICULTY_COLORS_H_
