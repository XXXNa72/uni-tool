#ifndef UNI_TOOL_SRC_FEATURES_UNLOCK_UNLOCK_H_
#define UNI_TOOL_SRC_FEATURES_UNLOCK_UNLOCK_H_

#include "core/core.h"

namespace chu::unlock {
struct Rule {
  W label, type, tag;
  bool openValue;
};
const std::array<Rule, 9>& rules();

// Flat, case-sensitive backup keys, e.g. unlock_A001_Music_0001.xml.
bool isKey(const W& key);
Path path(const Game& game, const W& key);
void verify(const W& key, const Bytes& before, const Bytes& after);

struct Entry {
  W key, pack;
  size_t kind;
  bool open;
  S hash;
};
struct Inventory {
  std::vector<Entry> entries;
  std::array<size_t, 9> skipped{};
  std::map<W, std::array<size_t, 9>> skippedByPack;
};
Inventory scan(const Game& game, const W& pack = {},
               std::function<void(size_t, size_t)> progress = {},
               std::stop_token stop = {});
std::vector<Change> plan(const Game& game, const std::vector<Entry>& selected,
                         bool open);
}  // namespace chu::unlock

#endif  // UNI_TOOL_SRC_FEATURES_UNLOCK_UNLOCK_H_
