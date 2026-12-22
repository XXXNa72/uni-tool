#ifndef UNI_TOOL_SRC_FEATURES_CAPTURE_GAME_WINDOW_H_
#define UNI_TOOL_SRC_FEATURES_CAPTURE_GAME_WINDOW_H_

#include "core/core.h"
#include <QImage>
#include <QRect>

namespace chu::capture {
bool isGame(HWND window, const Path& expected);
bool supportedClient(QSize client);
QRect physicalRect(QRect ref, QSize client);
QImage readPixels(HDC sourceDC, QRect physical);

// Only this tool's level badges may sit over a captured game client.
inline constexpr wchar_t levelBadge[] = L"uni-tool.level-badge";

// An omitted area returns a native-resolution frame. Crops use the game's
// 1920 x 1080 coordinates and are normalized to the specified size.
QImage readGame(HWND window, const Path& expected, QRect referenceArea = {});
}  // namespace chu::capture

#endif  // UNI_TOOL_SRC_FEATURES_CAPTURE_GAME_WINDOW_H_
