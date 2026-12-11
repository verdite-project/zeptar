/* The port's data folder (port/platform/data_dir.h): save states, quick saves. */
#include "data_dir.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#endif

static void make_folder(const char *path) {
#ifdef _WIN32
    _mkdir(path);
#else
    mkdir(path, 0755);
#endif
}

static const char *nonempty(const char *name) {
    const char *v = getenv(name);

    return v != NULL && *v != 0 ? v : NULL;
}

void port_data_folder(char *out, size_t size, const char *sub, int create) {
    const char *given = nonempty("ST_DATA_DIR");
    size_t n;

    if (given != NULL) {
        snprintf(out, size, "%s", given);
        if (create) {
            make_folder(out);
        }
    } else {
#ifdef _WIN32
        const char *base = nonempty("APPDATA");

        snprintf(out, size, "%s/zeptar", base != NULL ? base : ".");
#else
        const char *base = nonempty("XDG_DATA_HOME");
        const char *home = nonempty("HOME");

        if (base != NULL) {
            snprintf(out, size, "%s/zeptar", base);
        } else {
            char folder[1024];

            snprintf(folder, sizeof(folder), "%s/.local", home != NULL ? home : ".");
            if (create) {
                make_folder(folder);
            }
            snprintf(folder, sizeof(folder), "%s/.local/share", home != NULL ? home : ".");
            if (create) {
                make_folder(folder);
            }
            snprintf(out, size, "%s/zeptar", folder);
        }
#endif
        if (create) {
            make_folder(out);
        }
    }
    if (sub != NULL && *sub != 0) {
        n = strlen(out);
        snprintf(out + n, size - n, "/%s", sub);
        if (create) {
            make_folder(out);
        }
    }
}
