#ifndef UNI_TOOL_SRC_FEATURES_AUDIO_MUSIC_CUE_H_
#define UNI_TOOL_SRC_FEATURES_AUDIO_MUSIC_CUE_H_

#include "core/core.h"

namespace chu {
// Backup names are flat identifiers, never paths from a manifest.
bool isMusicKey(const W& key);
Path musicPath(const Game& game, const W& key);
void verifyMusicChange(const W& name, const Bytes& before, const Bytes& after);
struct MusicCue {
  W key;
  Bytes source;
  int offsetMs = 0, durationMs = 0;
  explicit MusicCue(W name, Bytes file);
  Change change(int milliseconds) const;
};
MusicCue findMusicCue(const Game& game, const Catalog& catalog,
                      const Song& song);
}  // namespace chu

#endif  // UNI_TOOL_SRC_FEATURES_AUDIO_MUSIC_CUE_H_
