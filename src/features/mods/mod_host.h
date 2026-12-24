#ifndef UNI_TOOL_SRC_FEATURES_MODS_MOD_HOST_H_
#define UNI_TOOL_SRC_FEATURES_MODS_MOD_HOST_H_

#include "core/core.h"
#include "features/constants/constants.h"
#include "runtime/contract.h"

namespace chu::mods {
using namespace runtime;
struct Profile {
  bool enabled = false;
  Options offsets{};
  bool active() const { return enabled && offsets.active(); }
};
struct LaunchPlan {
  Path script;
  Session prepared{};
};
// Produced without a live Host or any GUI objects. Only Host may install
// the profile and the per-game paths together.
class HostSnapshot {
  friend class Host;
  Path root, local, settings;
  Profile saved;
  W problem;
  bool showConstants = false;
};
class Host {
  Path root, local, settings;
  HANDLE mapping{};
  Session* state{};
  ULONGLONG startedAt{};
  Profile saved;
  std::unique_ptr<chu::constants::Overlay> overlay;
  void release();

 public:
  Host() = default;
  Host(const Host&) = delete;
  Host& operator=(const Host&) = delete;
  ~Host();
  static HostSnapshot readSnapshot(const Path& home, const Game& game,
                                   bool compatible, std::stop_token stop = {});
  void applySnapshot(const Game& game, const Catalog& catalog,
                     HostSnapshot snapshot);
  void load(const Path& home, const Game& game, const Catalog& catalog,
            bool compatible);
  void unload();
  bool constantsEnabled() const { return bool(overlay); }
  void paintResult(QImage& frame) const {
    if (overlay) overlay->paintResult(frame);
  }
  void constants(const Game&, const Catalog&, bool on, bool persist);
  const Profile& profile() const { return saved; }
  void save(const Profile& next);
  W status() const;
  W problem;
  static Session inspect(const Game&, const Options&, std::stop_token stop = {});
  LaunchPlan prepare(const Game&, const Path& launcher) const;
  void start(HWND, const Game&, const Path& launcher);
};
}  // namespace chu::mods

#endif  // UNI_TOOL_SRC_FEATURES_MODS_MOD_HOST_H_
