/* The releases of Shadow Tower zeptar plays (port/include/port/disc_release.h, docs/DISCS.md) */
#include <port/disc_release.h>

#include <string.h>

/* (the first: the program we build) */
static const PortDiscRelease releases[] = {
    { "SLUS_008.63", "SLUS-00863", "North America", PORT_LANGUAGE_ENGLISH, 0, 0, 9020, 10716, 1 },
    { "SLPS_014.20", "SLPS-01420", "Japan", PORT_LANGUAGE_JAPANESE, 0x6eca4, 0xbe766291u, 8844, 11436, 0 },
};
#define RELEASES (int)(sizeof releases / sizeof releases[0])

static const PortDiscRelease *open_release = &releases[0];

const PortDiscRelease *port_disc_release_at(int index) {
    return index >= 0 && index < RELEASES ? &releases[index] : NULL;
}

const PortDiscRelease *port_disc_release_by_boot(const char *boot) {
    int i;

    for (i = 0; i < RELEASES; i++) {
        if (strcmp(boot, releases[i].boot) == 0) {
            return &releases[i];
        }
    }
    return NULL;
}

/* the program after "cdrom:" and its backslashes in line[0, size), up to ';' or a space; 0 when there is one */
static int program_of_line(const char *line, unsigned int size, char *out, unsigned int out_size) {
    unsigned int at;

    for (at = 0; at + 6 <= size; at++) {
        unsigned int start = at + 6, end;

        if (strncmp(line + at, "cdrom:", 6) != 0) {
            continue;
        }
        while (start < size && (line[start] == '\\' || line[start] == '/')) {
            start++;
        }
        for (end = start; end < size && line[end] != ';' && line[end] != ' '; end++) {
        }
        if (end == start || end - start + 1 > out_size) {
            return -1;
        }
        memcpy(out, line + start, end - start);
        out[end - start] = '\0';
        return 0;
    }
    return -1;
}

int port_disc_boot_program(const char *cnf, unsigned int size, char *out, unsigned int out_size) {
    unsigned int at = 0;

    /* "BOOT = cdrom:\SLUS_008.63;1" */
    while (at < size) {
        unsigned int end = at, word = at;

        while (end < size && cnf[end] != '\n' && cnf[end] != '\r') {
            end++;
        }
        while (word < end && (cnf[word] == ' ' || cnf[word] == '\t')) {
            word++;
        }
        if (word + 4 <= end && strncmp(cnf + word, "BOOT", 4) == 0 &&
            memchr(cnf + word, ':', end - word) != NULL) {
            return program_of_line(cnf + word + 4, end - word - 4, out, out_size);
        }
        at = end + 1;
    }
    return -1;
}

const PortDiscRelease *port_disc_release(void) {
    return open_release;
}

void port_disc_release_use(const PortDiscRelease *release) {
    open_release = release;
}

unsigned int port_disc_hash(const unsigned char *bytes, unsigned int size) {
    unsigned int hash = 0x811c9dc5u;
    unsigned int i;

    for (i = 0; i < size; i++) {
        hash = (hash ^ bytes[i]) * 0x01000193u;
    }
    return hash;
}

unsigned int port_disc_release_mark(void) {
    const char *serial = open_release->serial;

    return open_release == &releases[0] ? 0 : port_disc_hash((const unsigned char *)serial, (unsigned int)strlen(serial));
}
