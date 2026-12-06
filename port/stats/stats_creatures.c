/*
 * The creature records off the disc for the creature book panel (port/include/port/stats.h, docs/STATS.md): each
 * area's creature types (FDAT.T member area * 10 + 3: a u32 size, then up to 16 records of 192 bytes, as
 * creature_types_load takes them), read once on first use. A kind placed in several areas can have different records
 * there; the one placed most often is the book's. Host code.
 */
#include <string.h>

#include <port/disc.h>
#include <port/stats.h>

#define AREAS 48
#define KINDS 151
#define VARIANTS 8
#define RECORD 192

typedef struct {
    unsigned short max_hp, resist[9];
    int count;
} Variant;

static struct {
    Variant v[VARIANTS];
    int variants, placed;
} kinds[KINDS];
static int loaded; /* 0 not yet, 1 read, -1 failed */

static unsigned int le16(const unsigned char *p) {
    return p[0] | p[1] << 8;
}

/* `n` bytes of the archive from byte `offset` of the member starting at sector `first` */
static int read_bytes(unsigned int lba, unsigned int first, unsigned char *out, unsigned int n) {
    unsigned char raw[2340];
    unsigned int i;

    for (i = 0; i * 2048 < n; i++) {
        unsigned int take = n - i * 2048 < 2048 ? n - i * 2048 : 2048;

        if (port_disc_read_raw(lba + first + i, raw) != 0) {
            return -1;
        }
        memcpy(out + i * 2048, raw + 12, take);
    }
    return 0;
}

static void add_record(const unsigned char *r) {
    unsigned int kind = le16(r + 0x10);
    Variant w;
    int i;

    if (kind >= KINDS) {
        return;
    }
    memset(&w, 0, sizeof w);
    w.max_hp = (unsigned short)le16(r + 0x32);
    for (i = 0; i < 9; i++) {
        w.resist[i] = (unsigned short)le16(r + 0x4a + i * 2);
    }
    kinds[kind].placed++;
    for (i = 0; i < kinds[kind].variants; i++) {
        Variant *v = &kinds[kind].v[i];

        if (v->max_hp == w.max_hp && memcmp(v->resist, w.resist, sizeof w.resist) == 0) {
            v->count++;
            return;
        }
    }
    if (kinds[kind].variants < VARIANTS) {
        w.count = 1;
        kinds[kind].v[kinds[kind].variants++] = w;
    }
}

static int load(void) {
    unsigned char head[2048], member[2 * 2048];
    unsigned int lba, size, count;
    int area, t;

    if (loaded != 0) {
        return loaded;
    }
    loaded = -1;
    memset(kinds, 0, sizeof kinds);
    if (port_disc_find("\\ST\\COM\\FDAT.T", &lba, &size) != 0 || read_bytes(lba, 0, head, 2048) != 0) {
        return -1;
    }
    count = le16(head);
    if (count < AREAS * 10 || 2 + (count + 1) * 2 > 2048) {
        return -1;
    }
    for (area = 0; area < AREAS; area++) {
        unsigned int m = area * 10 + 3;
        unsigned int first = le16(head + 2 + m * 2), end = le16(head + 2 + (m + 1) * 2);
        unsigned int n;

        if (end <= first) {
            continue;
        }
        n = (end - first) * 2048 < sizeof member ? (end - first) * 2048 : sizeof member;
        if (read_bytes(lba, first, member, n) != 0) {
            return -1;
        }
        for (t = 0; t < 16 && 4 + (t + 1) * RECORD <= (int)n; t++) {
            const unsigned char *r = member + 4 + t * RECORD;

            if (r[0] == 0xff) { /* (the end of the records: creature_types_link_scripts) */
                break;
            }
            add_record(r);
        }
    }
    loaded = 1;
    return 1;
}

int port_stats_creature(int kind, PortStatsCreature *out) {
    int i, best = 0;

    memset(out, 0, sizeof *out);
    if (kind < 0 || kind >= KINDS || load() != 1 || kinds[kind].variants == 0) {
        return -1;
    }
    for (i = 1; i < kinds[kind].variants; i++) {
        if (kinds[kind].v[i].count > kinds[kind].v[best].count) {
            best = i;
        }
    }
    out->kind = kind;
    out->max_hp = kinds[kind].v[best].max_hp;
    memcpy(out->resist, kinds[kind].v[best].resist, sizeof out->resist);
    out->placed = kinds[kind].placed;
    out->variants = kinds[kind].variants;
    return 0;
}
