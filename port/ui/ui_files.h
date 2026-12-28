// The player menu's documents, style sheets and logo (port/ui/res/), carried inside the program: ui_files.cpp is written
// from them by cmake/rmlui.cmake (st_ui_files)
#ifndef PORT_UI_UI_FILES_H
#define PORT_UI_UI_FILES_H

#include <cstddef>

struct UiFile {
    const char *name; // "menu.rml"
    const unsigned char *data;
    size_t size; // (data has a 0 after its size bytes)
};

extern const UiFile ui_files[];
extern const int ui_file_count;

#endif
