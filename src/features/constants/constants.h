#ifndef UNI_TOOL_SRC_FEATURES_CONSTANTS_CONSTANTS_H_
#define UNI_TOOL_SRC_FEATURES_CONSTANTS_CONSTANTS_H_

#include "core/core.h"
#include <QImage>
#include <QObject>
#include <QString>
#include <QRect>
#include <span>
#include <stop_token>

class QPainter;
namespace chu::constants {
// Gameplay and the results screen share the upper-right TRACK panel.
// All rectangles are in the 1920 x 1080 MATE 2.50 coordinate system.
inline const QRect selectionArea(70, 350, 1780, 424),
    trackArea(1360, 36, 495, 138);
struct Label {
  QRect box;
  QString text;
  int songId, difficulty;
  int light;
};
using Labels = std::vector<Label>;
class Index {
  using Signature = std::array<uint8_t, 8 * 6 * 3>;

 public:
  struct TrackState {
    Signature cover{};
    int difficulty = -1;
    std::optional<Label> level;
    bool visible() const { return difficulty >= 0; }
  };
  struct Source {
    Path jacket;
    int id;
    std::array<W, 6> constants;
  };
  static std::vector<Source> sources(std::span<const Song> songs);
  Index() = default;
  explicit Index(std::span<const Source> songs, std::stop_token stop);
  void add(const QImage& jacket, const Song& song) {
    add(jacket, song.id, song.constants);
  }
  // Input is just the indicated crop, at the reference resolution.
  Labels detect(const QImage& crop, const QRect& area,
                TrackState* state = nullptr) const;
  Labels scan(TrackState& state,
              const std::function<QImage(QRect)>& read) const;
  void paintResult(QImage& frame) const;
  size_t size() const { return entries.size(); }

 private:
  void add(const QImage& jacket, int id, const std::array<W, 6>& constants);
  struct Entry {
    Signature pixels;
    int id;
    std::array<W, 6> values;
  };
  std::vector<Entry> entries;
  static Signature fingerprint(const QImage& cover, int light);
  const Entry* match(const Signature& key, int difficulty, bool ready) const;
};
QImage readRegion(HDC sourceDC, QRect area, QSize client);
void paint(QPainter& painter, const QRect& rect, const Label& label);
class Overlay : public QObject {
 public:
  virtual void paintResult(QImage& frame) const = 0;
};
std::unique_ptr<Overlay> monitor(const Game& game, const Catalog& catalog);
}  // namespace chu::constants

#endif  // UNI_TOOL_SRC_FEATURES_CONSTANTS_CONSTANTS_H_
