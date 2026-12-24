#include "features/constants/constants.h"
#include "features/capture/game_window.h"
#include "ui/async_task.h"
#include "ui/ui.h"
#include <QPainter>
#include <QTimer>

namespace chu::constants {
void Index::paintResult(QImage& frame) const {
  if (!capture::supportedClient(frame.size())) return;
  // The game client DC excludes our separate badge window. Match this exact
  // frame, never the previous track or the last badge before focus changed.
  const auto card = frame.copy(capture::physicalRect(trackArea, frame.size()))
                        .scaled(trackArea.size(), Qt::IgnoreAspectRatio,
                                Qt::SmoothTransformation);
  const auto labels = detect(card, trackArea);
  if (labels.size() != 1) return;
  const auto& label = labels.front();
  const auto rect = capture::physicalRect(label.box, frame.size());
  QPainter painter(&frame);
  painter.setClipRect(rect);
  paint(painter, rect, label);
}

QImage readRegion(HDC sourceDC, QRect area, QSize client) {
  if ((area != selectionArea && area != trackArea) || client.isEmpty())
    return {};
  auto image =
      capture::readPixels(sourceDC, capture::physicalRect(area, client));
  if (image.isNull()) return {};
  if (image.size() == area.size()) return image;
  return image.scaled(area.size(), Qt::IgnoreAspectRatio,
                      Qt::SmoothTransformation);
}
namespace {
// Only the frontmost game's client DC is used. No desktop or frame storage.
QImage cropGame(HWND window, QRect area, QSize client) {
  HDC dc = GetDC(window);
  if (!dc) return {};
  auto image = readRegion(dc, area, client);
  ReleaseDC(window, dc);
  return image;
}
class NumberWindow final : public QWidget {
  Label value{};
  QRect bounds;

 public:
  NumberWindow()
      : QWidget(nullptr,
                Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
                    Qt::WindowTransparentForInput |
                    Qt::WindowDoesNotAcceptFocus | Qt::NoDropShadowWindowHint) {
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_QuitOnClose, false);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setAttribute(Qt::WA_NativeWindow);
  }
  ~NumberWindow() override {
    if (auto id = internalWinId())
      RemovePropW(reinterpret_cast<HWND>(id), capture::levelBadge);
  }
  void display(const Label& label, QRect position) {
    bool redraw = value.text != label.text || value.light != label.light;
    value = label;
    if (!isVisible() || bounds != position) {
      bounds = position;
      if (!isVisible()) {
        resize(position.size());
        // Establish the target monitor before showing on mixed-DPI desktops.
        SetWindowPos(reinterpret_cast<HWND>(winId()), nullptr, bounds.x(),
                     bounds.y(), bounds.width(), bounds.height(),
                     SWP_NOACTIVATE | SWP_NOZORDER);
        show();
        auto window = reinterpret_cast<HWND>(winId());
        SetPropW(window, capture::levelBadge, window);
      }
      SetWindowPos(reinterpret_cast<HWND>(winId()), HWND_TOPMOST, bounds.x(),
                   bounds.y(), bounds.width(), bounds.height(), SWP_NOACTIVATE);
      redraw = true;
    }
    if (redraw) update();
  }
  void paintEvent(QPaintEvent*) override {
    QPainter painter(this);
    paint(painter, rect(), value);
  }
};
class Monitor final : public Overlay {
  Path expected;
  // A pending cover read can safely outlive the catalog or this monitor.
  std::shared_ptr<const std::vector<Index::Source>> songs;
  std::optional<Index> index;
  Index::TrackState track;
  QTimer timer;
  std::array<std::unique_ptr<NumberWindow>, 5> numbers;
  ui::AsyncTask<Index> indexing;
  void hideFrom(size_t i = 0) {
    for (; i < numbers.size(); ++i)
      if (numbers[i]) numbers[i]->hide();
  }
  void indexReady() {
    try {
      index.emplace(indexing.get());
      songs.reset();
    } catch (const std::exception&) {
      timer.start(1000);
      return;
    }
    timer.start(150);
    refresh();
  }
  void refresh() {
    try {
      tick();
    } catch (const std::exception&) {
      hideFrom();
      timer.start(1000);
    }
  }
  void tick() {
    HWND window = GetForegroundWindow();
    if (!capture::isGame(window, expected)) {
      track = {};
      hideFrom();
      timer.setInterval(350);
      return;
    }
    if (!index) {
      // No frames can be recognized before the index is ready.
      timer.stop();
      indexing.start(
          [source = songs](std::stop_token stop) { return Index(*source, stop); },
          [this] { indexReady(); });
      return;
    }
    RECT r{};
    POINT origin{};
    if (!GetClientRect(window, &r) || !ClientToScreen(window, &origin) ||
        !capture::supportedClient(QSize(r.right, r.bottom))) {
      track = {};
      hideFrom();
      return;
    }
    const QSize client(r.right, r.bottom);
    auto labels = index->scan(track, [&](QRect area) {
      return window == GetForegroundWindow() ? cropGame(window, area, client)
                                             : QImage{};
    });
    if (window != GetForegroundWindow()) {
      track = {};
      labels.clear();
    }
    hideFrom(labels.size());
    for (size_t i = 0; i < labels.size(); ++i) {
      if (!numbers[i]) numbers[i] = std::make_unique<NumberWindow>();
      numbers[i]->display(
          labels[i],
          capture::physicalRect(labels[i].box, client)
              .translated(origin.x, origin.y));
    }
    timer.setInterval(track.visible() ? 110 : (labels.empty() ? 155 : 68));
  }

 public:
  Monitor(const Game& game, const Catalog& source)
      : expected(game.bin / appName),
        songs(std::make_shared<const std::vector<Index::Source>>(
            Index::sources(source.songs))) {
    connect(&timer, &QTimer::timeout, this, &Monitor::refresh);
    timer.start(150);
  }
  void paintResult(QImage& frame) const override {
    if (index) index->paintResult(frame);
  }
  ~Monitor() override {
    timer.stop();
    hideFrom();
  }
};
}  // namespace
std::unique_ptr<Overlay> monitor(const Game& game, const Catalog& catalog) {
  return std::make_unique<Monitor>(game, catalog);
}
}  // namespace chu::constants
