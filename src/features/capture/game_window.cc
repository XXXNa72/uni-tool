#include "features/capture/game_window.h"
#include <dwmapi.h>

#pragma comment(lib, "dwmapi.lib")

namespace chu::capture {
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

bool supportedClient(QSize client) {
  return client.width() >= 960 && client.height() >= 540 &&
         std::abs(client.width() * 9LL - client.height() * 16LL) <= 32;
}

QRect physicalRect(QRect ref, QSize client) {
  auto x = [&](int v) { return qRound(v * double(client.width()) / 1920.); };
  auto y = [&](int v) { return qRound(v * double(client.height()) / 1080.); };
  return QRect(QPoint(x(ref.left()), y(ref.top())),
               QPoint(x(ref.right() + 1) - 1, y(ref.bottom() + 1) - 1));
}

QImage readPixels(HDC sourceDC, QRect source) {
  if (!sourceDC || source.isEmpty() || source.x() < 0 || source.y() < 0)
    return {};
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
  return QImage(
      static_cast<const uchar*>(bits), source.width(), source.height(),
      source.width() * 4, QImage::Format_RGB32,
      [](void* handle) { DeleteObject(static_cast<HBITMAP>(handle)); }, bmp);
}

namespace {
bool cloaked(HWND window) {
  DWORD value = 0;
  return SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &value,
                                         sizeof(value))) &&
         value != 0;
}

bool unobstructed(HWND window, const RECT& screen) {
  // A virtual desktop's bounding box can include gaps between monitors.
  MONITORINFO monitor{};
  monitor.cbSize = sizeof(monitor);
  RECT overlap{};
  if (!GetMonitorInfoW(MonitorFromRect(&screen, MONITOR_DEFAULTTONULL),
                       &monitor) ||
      !IntersectRect(&overlap, &screen, &monitor.rcMonitor) ||
      !EqualRect(&overlap, &screen))
    return false;

  // A foreground window can still have topmost windows above it. Walk
  // towards the top, with a bound in case the Z order changes as we walk.
  unsigned count = 0;
  for (HWND other = GetWindow(window, GW_HWNDPREV); other;
       other = GetWindow(other, GW_HWNDPREV)) {
    if (++count > 512) return false;
    if (!IsWindowVisible(other) || IsIconic(other)) continue;
    DWORD owner = 0;
    GetWindowThreadProcessId(other, &owner);
    if (owner == GetCurrentProcessId() && GetPropW(other, levelBadge) == other)
      continue;
    if (cloaked(other)) continue;
    RECT bounds{};
    if (FAILED(DwmGetWindowAttribute(other, DWMWA_EXTENDED_FRAME_BOUNDS,
                                     &bounds, sizeof(bounds))) &&
        !GetWindowRect(other, &bounds))
      return false;
    if (IntersectRect(&overlap, &screen, &bounds)) return false;
  }
  return true;
}

bool visibleClient(HWND window, const Path& expected, DWORD pid, RECT& screen) {
  DWORD current = 0;
  POINT origin{};
  if (GetForegroundWindow() != window ||
      !GetWindowThreadProcessId(window, &current) || current != pid ||
      !isGame(window, expected) || cloaked(window) ||
      !GetClientRect(window, &screen) ||
      !supportedClient(QSize(screen.right, screen.bottom)) ||
      !ClientToScreen(window, &origin))
    return false;
  OffsetRect(&screen, origin.x, origin.y);
  return unobstructed(window, screen) && GetForegroundWindow() == window;
}
}  // namespace

QImage readGame(HWND window, const Path& expected, QRect referenceArea) {
  const bool full = referenceArea == QRect{};
  if (!window || (!full && (referenceArea.isEmpty() ||
                            !QRect(0, 0, 1920, 1080).contains(referenceArea))))
    return {};
  DWORD pid = 0;
  RECT before{}, after{};
  if (!GetWindowThreadProcessId(window, &pid) ||
      !visibleClient(window, expected, pid, before))
    return {};
  const QRect client(0, 0, before.right - before.left,
                     before.bottom - before.top);
  const QRect region =
      full ? client : physicalRect(referenceArea, client.size());
  if (!client.contains(region)) return {};

  // Never fall back to a screen DC, even when the game is running fullscreen.
  HDC dc = GetDC(window);
  if (!dc) return {};
  auto image = WindowFromDC(dc) == window ? readPixels(dc, region) : QImage{};
  ReleaseDC(window, dc);
  if (image.isNull() || !visibleClient(window, expected, pid, after) ||
      !EqualRect(&before, &after))
    return {};
  if (full || image.size() == referenceArea.size()) return image;
  return image.scaled(referenceArea.size(), Qt::IgnoreAspectRatio,
                      Qt::SmoothTransformation);
}
}  // namespace chu::capture
