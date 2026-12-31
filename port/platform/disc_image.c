/* One disc image file and its ISO 9660 folders (port/include/port/disc_image.h) */
#include <port/disc_image.h>

#include <ctype.h>
#include <string.h>

#include <port/host.h>

#define RAW_SECTOR 2352u
#define DATA_BYTES 2048u
#define DATA_AT 12u /* where a read sector's 2340 bytes have its data */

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
        memcpy(out + dir_len, q1 + 1, strlen(q1 + 1) + 1);
        found = 1;
    }
    fclose(f);
    return found ? 0 : -1;
}

static long long file_bytes(FILE *file) {
#ifdef _WIN32
    return _fseeki64(file, 0, SEEK_END) == 0 ? _ftelli64(file) : -1;
#else
    return fseeko(file, 0, SEEK_END) == 0 ? (long long)ftello(file) : -1;
#endif
}

void port_disc_image_close(PortDiscImage *image) {
    if (image->file != NULL) {
        fclose(image->file);
        image->file = NULL;
    }
    image->sectors = 0;
}

int port_disc_image_open(PortDiscImage *image, const char *path) {
    char bin[1024];
    size_t len = strlen(path);
    long long size;

    port_disc_image_close(image);
    if (len > 4 && (strcmp(path + len - 4, ".cue") == 0 || strcmp(path + len - 4, ".CUE") == 0)) {
        if (cue_bin_path(path, bin, sizeof bin) != 0) {
            port_log("[disc] %s: no FILE line\n", path);
            return -1;
        }
        path = bin;
    }
    snprintf(image->path, sizeof image->path, "%s", path);
    image->file = fopen(path, "rb");
    if (image->file == NULL) {
        port_log("[disc] cannot open %s\n", path);
        return -1;
    }
    /* unbuffered: a read then takes the same path through the C library every time, whatever this
     * run read before, so it leaves the same bytes below the game's frames (docs/SAVE_STATES.md) */
    setvbuf(image->file, NULL, _IONBF, 0);
    size = file_bytes(image->file);
    if (size > 0 && size % RAW_SECTOR == 0) {
        image->sector_bytes = RAW_SECTOR;
    } else if (size > 0 && size % DATA_BYTES == 0) {
        image->sector_bytes = DATA_BYTES;
    } else {
        port_log("[disc] %s: %lld bytes is neither 2352- nor 2048-byte sectors\n", path, size);
        port_disc_image_close(image);
        return -1;
    }
    image->sectors = (unsigned int)(size / image->sector_bytes);
    port_log("[disc] %s: %u sectors of %u bytes\n", path, image->sectors, image->sector_bytes);
    return 0;
}

void port_disc_empty_data_sector(unsigned char out[2340]) {
    memset(out, 0, 2340);
    out[3] = 2; /* mode */
    out[6] = out[10] = 0x08; /* submode: data */
}

int port_disc_image_read(PortDiscImage *image, unsigned int lba, unsigned char out[2340]) {
    if (image->file == NULL || lba >= image->sectors) {
        return -1;
    }
#ifdef _WIN32
    if (_fseeki64(image->file, (long long)lba * image->sector_bytes, SEEK_SET) != 0) {
        return -1;
    }
#else
    if (fseeko(image->file, (off_t)lba * image->sector_bytes, SEEK_SET) != 0) {
        return -1;
    }
#endif
    if (image->sector_bytes == RAW_SECTOR) {
        unsigned char raw[RAW_SECTOR];

        if (fread(raw, 1, sizeof raw, image->file) != sizeof raw) {
            return -1;
        }
        memcpy(out, raw + 12, 2340);
        return 0;
    }
    port_disc_empty_data_sector(out);
    return fread(out + DATA_AT, 1, DATA_BYTES, image->file) == DATA_BYTES ? 0 : -1;
}

/* ---- ISO 9660 ----------------------------------------------------------------------------------- */

static unsigned int le32(const unsigned char *p) {
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned int)p[3] << 24);
}

static int read_data(const PortDiscSectors *sectors, unsigned int lba, unsigned char out[DATA_BYTES]) {
    unsigned char raw[2340];

    if (sectors->read(sectors->disc, lba, raw) != 0) {
        return -1;
    }
    memcpy(out, raw + DATA_AT, DATA_BYTES);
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

typedef struct {
    unsigned int lba, size;
} Extent;

/* the folder read record by record; `sector` holds the one the record is in */
typedef struct {
    const PortDiscSectors *sectors;
    Extent folder;
    unsigned int offset, at; /* the sector's, from the folder's start; the next record's in it */
    int read;                /* `sector` is read */
    unsigned char sector[DATA_BYTES];
} Folder;

/* the next record, NULL at the folder's end; *damaged when that is because it cannot be read */
static const unsigned char *next_record(Folder *f, int *damaged) {
    while (f->offset < f->folder.size) {
        const unsigned char *record;

        if (!f->read) {
            if (read_data(f->sectors, f->folder.lba + f->offset / DATA_BYTES, f->sector) != 0) {
                *damaged = 1;
                return NULL;
            }
            f->read = 1;
            f->at = 0;
        }
        if (f->at >= DATA_BYTES || f->sector[f->at] == 0) {
            f->offset += DATA_BYTES;
            f->read = 0;
            continue;
        }
        record = f->sector + f->at;
        /* (a damaged disc: a record never goes over a sector's end, nor its name over the record's) */
        if (record[0] < 34 || f->at + record[0] > DATA_BYTES || 33u + record[32] > record[0]) {
            port_log("[disc] a damaged directory in sector %u\n", f->folder.lba + f->offset / DATA_BYTES);
            *damaged = 1;
            return NULL;
        }
        f->at += record[0];
        return record;
    }
    return NULL;
}

/* the root folder; 0 on success */
static int root_folder(const PortDiscSectors *sectors, Extent *out) {
    unsigned char sector[DATA_BYTES];

    if (read_data(sectors, 16, sector) != 0 || sector[0] != 1 || memcmp(sector + 1, "CD001", 5) != 0) {
        port_log("[disc] no ISO 9660 volume descriptor\n");
        return -1;
    }
    out->lba = le32(sector + 156 + 2);
    out->size = le32(sector + 156 + 10);
    return 0;
}

/* the entry of `folder` named by the `size` letters of `name`, into *out; 0 on success */
static int find_in(const PortDiscSectors *sectors, Extent folder, const char *name, size_t size, Extent *out) {
    Folder f;
    const unsigned char *record;
    int damaged = 0;

    memset(&f, 0, sizeof f);
    f.sectors = sectors;
    f.folder = folder;
    while ((record = next_record(&f, &damaged)) != NULL) {
        if (name_matches(record + 33, record[32], name, size)) {
            out->lba = le32(record + 2);
            out->size = le32(record + 10);
            return 0;
        }
    }
    return -1;
}

int port_iso_find(const PortDiscSectors *sectors, const char *path, unsigned int *lba, unsigned int *size) {
    Extent at;

    if (root_folder(sectors, &at) != 0) {
        return -1;
    }
    path += strspn(path, "\\/");
    if (*path == '\0') {
        return -1;
    }
    while (*path != '\0') {
        const size_t part = strcspn(path, "\\/");

        if (find_in(sectors, at, path, part, &at) != 0) {
            return -1;
        }
        path += part;
        path += *path != '\0';
    }
    *lba = at.lba;
    *size = at.size;
    return 0;
}

int port_iso_folder_extent(const PortDiscSectors *sectors, const char *path, unsigned int *first, unsigned int *end) {
    enum { FOLDER = 2 }; /* a record's flag */
    Folder f;
    const unsigned char *record;
    int damaged = 0;
    unsigned int from = 0xffffffffu, to = 0;

    memset(&f, 0, sizeof f);
    f.sectors = sectors;
    if (port_iso_find(sectors, path, &f.folder.lba, &f.folder.size) != 0) {
        return -1;
    }
    while ((record = next_record(&f, &damaged)) != NULL) {
        const unsigned int lba = le32(record + 2), sectors_long = le32(record + 10) / DATA_BYTES +
                                                                  (le32(record + 10) % DATA_BYTES != 0);

        if ((record[25] & FOLDER) != 0 || sectors_long > 0xffffffffu - lba) {
            continue;
        }
        from = lba < from ? lba : from;
        to = lba + sectors_long > to ? lba + sectors_long : to;
    }
    if (damaged || to <= from) {
        return -1;
    }
    *first = from;
    *end = to;
    return 0;
}
