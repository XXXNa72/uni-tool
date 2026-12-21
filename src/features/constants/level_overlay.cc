#include "features/constants/constants.h"
#include "ui/ui.h"
#include <QPainter>
#include <QTimer>

namespace chu::constants {
namespace {
bool isGame(HWND window, const Path& expected) {
  if (!window || IsIconic(window) || !IsWindowVisible(window)) return false;
  DWORD pid = 0;
  GetWindowThreadProcessId(window, &pid);
  if (!pid || pid == GetCurrentProcessId()) return false;
  HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!process) return false;
  wchar_t buffer[32768];
  DWORD count = DWORD(std::size(buffer));
  const bool ok = QueryFullProcessImageNameW(process, 0, buffer, &count) &&
                  _wcsicmp(buffer, expected.c_str()) == 0;
  CloseHandle(process);
  return ok;
}
QRect physicalRect(QRect ref, QSize client) {
  auto x = [&](int v) { return qRound(v * client.width() / 1920.); };
  auto y = [&](int v) { return qRound(v * client.height() / 1080.); };
  return QRect(QPoint(x(ref.left()), y(ref.top())),
               QPoint(x(ref.right() + 1) - 1, y(ref.bottom() + 1) - 1));
}
}  // namespace
QImage readRegion(HDC sourceDC, QRect area, QSize client) {
  if (!sourceDC || (area != selectionArea && area != trackArea) ||
      client.isEmpty())
    return {};
  const QRect source = physicalRect(area, client);
  HDC mem = CreateCompatibleDC(sourceDC);
  if (!mem) return {};
  // Request a top-down, opaque RGB buffer explicitly. A compatible bitmap
  // can be bottom-up, depending on the DC used by the compositor.
  BITMAPINFO info{};
  auto& header = info.bmiHeader;
  header.biSize = sizeof(header);
  header.biWidth = source.width();
  header.biHeight = -source.height();
  header.biPlanes = 1;
  header.biBitCount = 32;
  header.biCompression = BI_RGB;
  void* bits = nullptr;
  HBITMAP bmp =
      CreateDIBSection(sourceDC, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
  bool ok = false;
  if (bmp && bits) {
    auto prev = SelectObject(mem, bmp);
    if (prev && prev != HGDI_ERROR) {
      ok = BitBlt(mem, 0, 0, source.width(), source.height(), sourceDC,
                  source.x(), source.y(), SRCCOPY) &&
           GdiFlush();
      SelectObject(mem, prev);
    }
  }
  DeleteDC(mem);
  if (!ok) {
    if (bmp) DeleteObject(bmp);
    return {};
  }
  QImage image(
      static_cast<const uchar*>(bits), source.width(), source.height(),
      source.width() * 4, QImage::Format_RGB32,
      [](void* handle) { DeleteObject(static_cast<HBITMAP>(handle)); }, bmp);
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
class Monitor final : public QObject {
  Path expected;
  const Catalog& catalog;
  std::atomic_bool cancelled{false};
  std::future<Index> indexing;
  std::optional<Index> index;
  Index::TrackState track;
  QTimer timer;
  std::array<std::unique_ptr<NumberWindow>, 5> numbers;
  void hideFrom(size_t i = 0) {
    for (; i < numbers.size(); ++i)
      if (numbers[i]) numbers[i]->hide();
  }
  void tick() {
    HWND window = GetForegroundWindow();
    if (!isGame(window, expected)) {
      track = {};
      hideFrom();
      timer.setInterval(350);
      return;
    }
    if (!index) {
      if (!indexing.valid()) {
        indexing = std::async(std::launch::async,
                              [this] { return Index(catalog, cancelled); });
        return;
      }
      if (indexing.wait_for(std::chrono::milliseconds(0)) !=
          std::future_status::ready)
        return;
      index.emplace(indexing.get());
    }
    RECT r{};
    POINT origin{};
    if (!GetClientRect(window, &r) || !ClientToScreen(window, &origin) ||
        r.right < 960 || r.bottom < 540 ||
        std::abs(r.right * 9 - r.bottom * 16) > 32) {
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
          physicalRect(labels[i].box, client).translated(origin.x, origin.y));
    }
    timer.setInterval(track.visible() ? 110 : (labels.empty() ? 155 : 68));
  }

 public:
  Monitor(const Game& game, const Catalog& source)
      : expected(game.bin / appName), catalog(source) {
    connect(&timer, &QTimer::timeout, this, [this] {
      try {
        tick();
      } catch (const std::exception&) {
        hideFrom();
        timer.setInterval(1000);
      }
    });
    timer.start(150);
  }
  ~Monitor() override {
    timer.stop();
    hideFrom();
    cancelled = true;
    if (indexing.valid()) indexing.wait();
  }
};
}  // namespace
std::unique_ptr<QObject> monitor(const Game& game, const Catalog& catalog) {
  return std::make_unique<Monitor>(game, catalog);
}
}  // namespace chu::constants
