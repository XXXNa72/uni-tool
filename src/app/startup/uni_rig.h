#ifndef UNI_TOOL_SRC_APP_STARTUP_UNI_RIG_H_
#define UNI_TOOL_SRC_APP_STARTUP_UNI_RIG_H_

#include <QImage>
#include <QPointF>
class QPainter;

namespace chu::greeting {
// Layer coordinates in the original 860 x 960 illustration.
class UniRig {
 public:
  UniRig();
  bool ready() const {
    return !art.isNull() && waving.size() == QSize(402, 850);
  }
  void paint(QPainter& p, double ms, QPointF origin, double scale) const;

 private:
  QImage art, waving;
};
}  // namespace chu::greeting

#endif  // UNI_TOOL_SRC_APP_STARTUP_UNI_RIG_H_
