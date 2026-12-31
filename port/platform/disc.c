/*
 * The game's disc image (port/include/port/disc.h): a raw .bin of 2352-byte
 * mode 2 sectors (or the .bin a .cue names), or a 2048-byte .iso, with the ISO
 * 9660 lookup CdSearchFile needs.
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <port/disc.h>
#include <port/host.h>

static FILE *image;
static unsigned int sector_bytes; /* 2352 or 2048 */
static unsigned int sector_count;
static char image_path[1024];
static const PortDiscWatch *watch; /* NULL: nothing looks on */
static const PortDiscOver *put_over; /* NULL: the image as it is */
static PortDiscCorrect correct_sector; /* NULL: the sectors as they are */

unsigned int port_disc_sectors(void) {
    return image == NULL ? 0 : sector_count;
}

void port_disc_put_over(const PortDiscOver *over) {
    put_over = over;
}

void port_disc_correct(PortDiscCorrect correct) {
    correct_sector = correct;
}

const char *port_disc_image(unsigned int *bytes) {
    *bytes = sector_bytes;
    return image == NULL ? "" : image_path;
}

void port_disc_watch(const PortDiscWatch *w) {
    watch = w;
}

/* the .bin a .cue's first FILE line names, beside the .cue */
static int cue_bin_path(const char *cue, char *out, size_t out_size) {
    FILE *f = fopen(cue, "rb");
    char line[1024];
    int found = 0;

    if (f == NULL) {
        return -1;
    }
    while (!found && fgets(line, sizeof line, f) != NULL) {
        char *q1;
        char *q2;
        const char *slash;
        size_t dir_len;

        if (strncmp(line, "FILE", 4) != 0 || (q1 = strchr(line, '"')) == NULL ||
                (q2 = strchr(q1 + 1, '"')) == NULL) {
            continue;
        }
        *q2 = '\0';
        slash = strrchr(cue, '/');
        if (strrchr(cue, '\\') > slash) {
            slash = strrchr(cue, '\\');
        }
        dir_len = slash ? (size_t)(slash - cue + 1) : 0;
        if (dir_len + strlen(q1 + 1) + 1 > out_size) {
            break;
        }
        memcpy(out, cue, dir_len);
        strcpy(out + dir_len, q1 + 1);
        found = 1;
    }
    fclose(f);
    return found ? 0 : -1;
}

int port_disc_open(const char *path) {
    char bin[1024];
    size_t len = strlen(path);
    long long size;

    if (len > 4 && (strcmp(path + len - 4, ".cue") == 0 || strcmp(path + len - 4, ".CUE") == 0)) {
        if (cue_bin_path(path, bin, sizeof bin) != 0) {
            port_log("[disc] %s: no FILE line\n", path);
            return -1;
        }
        path = bin;
    }
    if (image != NULL) {
        fclose(image);
    }
    snprintf(image_path, sizeof image_path, "%s", path);
    image = fopen(path, "rb");
    if (image == NULL) {
        port_log("[disc] cannot open %s\n", path);
        return -1;
    }
    /* unbuffered: a read then takes the same path through the C library every time, whatever this
     * run read before, so it leaves the same bytes below the game's frames (docs/SAVE_STATES.md) */
    setvbuf(image, NULL, _IONBF, 0);
#ifdef _WIN32
    _fseeki64(image, 0, SEEK_END);
    size = _ftelli64(image);
#else
    fseeko(image, 0, SEEK_END);
    size = (long long)ftello(image);
#endif
    if (size > 0 && size % 2352 == 0) {
        sector_bytes = 2352;
    } else if (size > 0 && size % 2048 == 0) {
        sector_bytes = 2048;
    } else {
        port_log("[disc] %s: %lld bytes is neither 2352- nor 2048-byte sectors\n", path, size);
        fclose(image);
        image = NULL;
        return -1;
    }
    sector_count = (unsigned int)(size / sector_bytes);
    port_log("[disc] %s: %u sectors of %u bytes\n", path, sector_count, sector_bytes);
    return 0;
}

/* a data sector's 2340 bytes with nothing in it yet: a form 1 header and subheader */
static void empty_data_sector(unsigned char out[2340]) {
    memset(out, 0, 2340);
    out[3] = 2; /* mode */
    out[6] = out[10] = 0x08; /* submode: data */
}

int port_disc_read_raw(unsigned int lba, unsigned char out[2340]) {
    int ok;

    if (image == NULL) {
        return -1;
    }
    if (lba == PORT_DISC_EMPTY_SECTOR) {
        empty_data_sector(out);
        return 0;
    }
    if (lba >= sector_count) {
        const unsigned char *data = NULL;

        if (put_over == NULL || !put_over->sector(lba, &data, &lba)) {
            return -1;
        }
        if (data != NULL) {
            empty_data_sector(out);
            memcpy(out + 12, data, 2048);
            return 0;
        }
        if (lba >= sector_count) {
            return -1;
        }
    }
    if (watch != NULL) {
        watch->starts(lba);
    }
#ifdef _WIN32
    _fseeki64(image, (long long)lba * sector_bytes, SEEK_SET);
#else
    fseeko(image, (off_t)lba * sector_bytes, SEEK_SET);
#endif
    if (sector_bytes == 2352) {
        unsigned char raw[2352];

        ok = fread(raw, 1, sizeof raw, image) == sizeof raw;
        if (watch != NULL) {
            watch->done();
        }
        if (!ok) {
            return -1;
        }
        memcpy(out, raw + 12, 2340);
        if (correct_sector != NULL) {
            correct_sector(lba, out + 12);
        }
        return 0;
    }
    /* an .iso keeps only the data: the rest is made up around it */
    empty_data_sector(out);
    ok = fread(out + 12, 1, 2048, image) == 2048;
    if (watch != NULL) {
        watch->done();
    }
    if (ok && correct_sector != NULL) {
        correct_sector(lba, out + 12);
    }
    return ok ? 0 : -1;
}

static unsigned int le32(const unsigned char *p) {
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned int)p[3] << 24);
}

/* reads a data sector's 2048 bytes */
static int read_data(unsigned int lba, unsigned char out[2048]) {
    unsigned char raw[2340];

    if (port_disc_read_raw(lba, raw) != 0) {
        return -1;
    }
    memcpy(out, raw + 12, 2048);
    return 0;
}

/* compares an ISO 9660 name (upper case, may end ";1") with one path component */
static int name_matches(const unsigned char *name, unsigned int name_len, const char *part, size_t part_len) {
    size_t i;

    /* the component may leave out the version (";1") the record has */
    if (part_len < name_len && name[part_len] == ';' && memchr(part, ';', part_len) == NULL) {
        name_len = (unsigned int)part_len;
    }
    if (name_len != part_len) {
        return 0;
    }
    for (i = 0; i < part_len; i++) {
        if (toupper((unsigned char)part[i]) != toupper(name[i])) {
            return 0;
        }
    }
    return 1;
}

int port_disc_find(const char *path, unsigned int *lba_out, unsigned int *size_out) {
    unsigned char sector[2048];
    unsigned int dir_lba;
    unsigned int dir_size;

    if (put_over != NULL && put_over->find(path, lba_out, size_out)) {
        return 0;
    }
    if (read_data(16, sector) != 0 || sector[0] != 1 || memcmp(sector + 1, "CD001", 5) != 0) {
        port_log("[disc] no ISO 9660 volume descriptor\n");
        return -1;
    }
    dir_lba = le32(sector + 156 + 2);
    dir_size = le32(sector + 156 + 10);
    while (*path == '\\' || *path == '/') {
        path++;
    }
    while (*path != '\0') {
        const char *end = path;
        size_t part_len;
        unsigned int offset;
        int found = 0;
        int last;

        while (*end != '\0' && *end != '\\' && *end != '/') {
            end++;
        }
        part_len = (size_t)(end - path);
        last = *end == '\0';
        for (offset = 0; offset < dir_size && !found; offset += 2048) {
            unsigned int at = 0;

            if (read_data(dir_lba + offset / 2048, sector) != 0) {
                return -1;
            }
            while (at < 2048 && sector[at] != 0) {
                const unsigned char *rec = sector + at;

                /* (a damaged disc: a record never goes over a sector's end, nor its name over the record's) */
                if (rec[0] < 34 || at + rec[0] > 2048 || 33u + rec[32] > rec[0]) {
                    port_log("[disc] a damaged directory in sector %u\n", dir_lba + offset / 2048);
                    return -1;
                }
                if (name_matches(rec + 33, rec[32], path, part_len)) {
                    dir_lba = le32(rec + 2);
                    dir_size = le32(rec + 10);
                    found = 1;
                    break;
                }
                at += rec[0];
            }
        }
        if (!found) {
            return -1;
        }
        if (last) {
            *lba_out = dir_lba;
            *size_out = dir_size;
            return 0;
        }
        path = end + 1;
    }
    return -1;
}
