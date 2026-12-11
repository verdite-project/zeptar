/* port/platform/data_dir.c: the folder the port keeps its own files in. Host code. */
#ifndef PORT_DATA_DIR_H
#define PORT_DATA_DIR_H

#include <stddef.h>

/* <data>/<sub> into out (sub NULL or "": <data> itself), where <data> is $ST_DATA_DIR when set, else
 * %APPDATA%\zeptar on Windows, $XDG_DATA_HOME/zeptar (or ~/.local/share/zeptar)
 * elsewhere. create: make the folders that are missing. */
void port_data_folder(char *out, size_t size, const char *sub, int create);

#endif
