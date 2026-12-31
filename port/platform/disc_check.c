/* Is it the disc the game plays, and the disc remembered for the next start (port/include/port/disc_check.h) */
#include <port/disc_check.h>

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include <port/disc.h>
#include <port/disc_release.h>

#include "data_dir.h"

static void say(char *why, size_t why_size, const char *text) {
    if (why != NULL && why_size > 0) {
        snprintf(why, why_size, "%s", text);
    }
}

static int ends_with(const char *text, const char *end) {
    size_t n = strlen(text), m = strlen(end);
    size_t i;

    if (n < m) {
        return 0;
    }
    for (i = 0; i < m; i++) {
        if (tolower((unsigned char)text[n - m + i]) != tolower((unsigned char)end[i])) {
            return 0;
        }
    }
    return 1;
}

/* "SLUS_008.63" as a disc's label writes it: "SLUS-00863" */
static void serial_text(const char *program, char *out, size_t size) {
    size_t n = 0;

    for (; *program != '\0' && n + 1 < size; program++) {
        if (*program == '_') {
            out[n++] = '-';
        } else if (*program != '.') {
            out[n++] = *program;
        }
    }
    out[n] = '\0';
}

/* "North America (SLUS-00863) or Japan (SLPS-01420)" */
static void releases_text(char *out, size_t size) {
    const PortDiscRelease *release;
    size_t n = 0;
    int i;

    out[0] = '\0';
    for (i = 0; (release = port_disc_release_at(i)) != NULL && n < size; i++) {
        n += (size_t)snprintf(out + n, size - n, "%s%s (%s)", i > 0 ? " or " : "", release->region, release->serial);
    }
}

int port_disc_check(const char *path, char *why, size_t why_size) {
    char program[64], serial[64], releases[128], text[320];
    int boots;
    unsigned int lba, bytes;
    FILE *f;

    if (path == NULL || *path == '\0') {
        say(why, why_size, "No disc was given.");
        return -1;
    }
    if (ends_with(path, ".chd")) {
        say(why, why_size, "CHD images are not supported yet. Convert to .bin/.cue with chdman extractcd.");
        return -1;
    }
    f = fopen(path, "rb");
    if (f == NULL) {
        say(why, why_size, "That file cannot be opened. Is it still there?");
        return -1;
    }
    fclose(f);
    if (port_disc_open(path) != 0) {
        say(why, why_size, ends_with(path, ".cue")
                               ? "The .bin named in the .cue cannot be opened. Keep both in one folder."
                               : "Unsupported file. Use a .bin/.cue or .iso disc image.");
        return -1;
    }
    boots = port_disc_boot_program_read(program, sizeof program);
    if (boots == -1) {
        say(why, why_size, "That disc has no SYSTEM.CNF, so it is not a PS1 game disc.");
        return -1;
    }
    if (boots != 0) {
        say(why, why_size, "That disc's SYSTEM.CNF names no program, so it is not a PS1 game disc.");
        return -1;
    }
    if (port_disc_release_by_boot(program) == NULL) {
        serial_text(program, serial, sizeof serial);
        releases_text(releases, sizeof releases);
        snprintf(text, sizeof text, "Wrong disc (%s). Zeptar requires Shadow Tower for %s.", serial, releases);
        say(why, why_size, text);
        return -1;
    }
    if (port_disc_find("\\ST\\COM\\FDAT.T", &lba, &bytes) != 0 || bytes == 0) {
        say(why, why_size, "The disc image is incomplete (no ST\\COM\\FDAT.T).");
        return -1;
    }
    say(why, why_size, "");
    return 0;
}

static void remembered_file(char *out, size_t size, int create) {
    size_t n;

    port_data_folder(out, size - 16, NULL, create);
    n = strlen(out);
    snprintf(out + n, size - n, "/disc.txt");
}

int port_disc_remembered(char *out, size_t size) {
    char file[1100];
    FILE *f;
    size_t n;

    remembered_file(file, sizeof file, 0);
    f = fopen(file, "rb");
    if (f == NULL) {
        return -1;
    }
    n = fread(out, 1, size - 1, f);
    fclose(f);
    out[n] = '\0';
    while (n > 0 && (out[n - 1] == '\n' || out[n - 1] == '\r')) {
        out[--n] = '\0';
    }
    return n > 0 ? 0 : -1;
}

int port_disc_remember(const char *path) {
    char file[1100];
    FILE *f;
    int ok;

    remembered_file(file, sizeof file, 1);
    f = fopen(file, "wb");
    if (f == NULL) {
        return -1;
    }
    ok = fprintf(f, "%s\n", path) > 0;
    return fclose(f) == 0 && ok ? 0 : -1;
}
