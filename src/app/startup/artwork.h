#ifndef UNI_TOOL_SRC_APP_STARTUP_ARTWORK_H_
#define UNI_TOOL_SRC_APP_STARTUP_ARTWORK_H_

#include <QImage>
#include <windows.h>

namespace chu::greeting {
inline QImage embeddedPng(int id) {
  const auto module = GetModuleHandleW(nullptr);
  const auto data = FindResourceW(module, MAKEINTRESOURCEW(id), RT_RCDATA);
  if (!data) return QImage{};
  const auto ptr = LoadResource(module, data);
  const auto bytes =
      ptr ? static_cast<const uchar*>(LockResource(ptr)) : nullptr;
  if (!bytes) return QImage{};
  return QImage::fromData(bytes, int(SizeofResource(module, data)), "PNG")
      .convertToFormat(QImage::Format_ARGB32_Premultiplied);
}
}  // namespace chu::greeting

#endif  // UNI_TOOL_SRC_APP_STARTUP_ARTWORK_H_
