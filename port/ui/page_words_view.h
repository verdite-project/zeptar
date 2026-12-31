// The words the port writes on a page of the game's (port/include/port/page_words.h), drawn as part of the picture. Main
// thread (the menus').
#ifndef PORT_UI_PAGE_WORDS_VIEW_H
#define PORT_UI_PAGE_WORDS_VIEW_H

#include "hud_canvas.h"

// nothing unless the game's newest frame is such a page
void page_words_view_draw(hud::Canvas &canvas);

#endif
