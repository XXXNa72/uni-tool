#ifndef UNI_TOOL_SRC_CORE_IO_H_
#define UNI_TOOL_SRC_CORE_IO_H_

#include "core/core.h"

namespace chu {
void ioError(const W& what, const Path& p);
W uniqueId();
void ensureGameClosed();
}  // namespace chu

#endif  // UNI_TOOL_SRC_CORE_IO_H_
