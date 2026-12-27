// The game's save picture (port/card_icon.h) as the files a desktop reads: a PNG a size, and Windows' .ico with several.
// Bytes in memory, no window: tested on its own (tests/launcher_test.cpp).
#pragma once

#include <port/card_icon.h>

#include <string>

namespace launcher {

// The picture enlarged `times` over, so 16 * times pixels a side
std::string icon_png(const PortCardIcon &icon, int times);

// Windows' .ico: 16, 32, 48, 64, 128 and 256 pixels a side
std::string icon_ico(const PortCardIcon &icon);

} // namespace launcher
