/* The North American release's corrections, made to another release's data (port/include/port/disc_fixes.h) */
#include <port/disc_fixes.h>

#include <string.h>

#include <port/disc.h>
#include <port/host.h>

#define SECTOR_BYTES 2048u
#define SECTOR_DATA 12u /* where port_disc_read_raw's bytes have the sector's data */

#define FDAT "\\ST\\COM\\FDAT.T"
#define M06 "\\ST\\CHR0\\M06.T"
#define M09 "\\ST\\CHR0\\M09.T"

/*
 * Japan's (docs/DISCS.md "The fixes"). A member's last word is its checksum (cd_checksum_mismatch), so a fix changes
 * that too.
 * - FDAT 2, 322, 402: the overlay of the areas with none of their own is numbered 54, in our program 55;
 * - FDAT 151, 203, 303: single values of an area's objects;
 * - FDAT 480: an entry of the common tables;
 * - M06, M09: creatures without a checksum, which the game would read again and again.
 */
static const PortDiscFix japan[] = {
    { FDAT, 2, 0x0, 0x00000036u, 0x00000037u },
    { FDAT, 2, 0x27fc, 0x1528620fu, 0x15286210u },
    { FDAT, 322, 0x0, 0x00000036u, 0x00000037u },
    { FDAT, 322, 0x27fc, 0x1528620fu, 0x15286210u },
    { FDAT, 402, 0x0, 0x00000036u, 0x00000037u },
    { FDAT, 402, 0x27fc, 0x1528620fu, 0x15286210u },
    { FDAT, 151, 0x2c8, 0x01713801u, 0x01713800u },
    { FDAT, 151, 0x3ac, 0x00c87101u, 0x00c87100u },
    { FDAT, 151, 0x8c8, 0x038fc801u, 0x038fc800u },
    { FDAT, 151, 0x1444, 0x03713801u, 0x03713800u },
    { FDAT, 151, 0xc784, 0xe8000000u, 0xe0000000u },
    { FDAT, 151, 0xc788, 0xf0ff407fu, 0xf0ff007fu },
    { FDAT, 151, 0xc814, 0x5801008cu, 0x5001008cu },
    { FDAT, 151, 0xc834, 0xfffd0000u, 0xfffc0000u },
    { FDAT, 151, 0xfffc, 0xe888c181u, 0xd887817du },
    { FDAT, 203, 0x2e78, 0x00be0e32u, 0x00520e32u },
    { FDAT, 203, 0x8ffc, 0xb5c7d3a2u, 0xb55bd3a2u },
    { FDAT, 303, 0x274, 0x27100000u, 0x270f0000u },
    { FDAT, 303, 0x8ffc, 0xd987e896u, 0xd986e896u },
    { FDAT, 480, 0x175c, 0x00ff00ffu, 0x00ff0033u },
    { FDAT, 480, 0x1760, 0x04b00000u, 0x08000000u },
    { FDAT, 480, 0x1764, 0x000001f4u, 0x00000400u },
    { FDAT, 480, 0x107fc, 0x1deebe0cu, 0x213ebf4cu },
    { M06, 3, 0x77fc, 0x20e4d05du, 0x2ee8c28du },
    { M06, 8, 0x77fc, 0x20e4d05du, 0x2ee8c28du },
    { M06, 13, 0x7ffc, 0xd12c0425u, 0x4894f2a4u },
    { M06, 18, 0x2ffc, 0x00000000u, 0xb6d9b7cfu },
    { M06, 23, 0x77fc, 0x20e4d05du, 0x2ee8c28du },
    { M06, 28, 0x77fc, 0x20e4d05du, 0x2ee8c28du },
    { M06, 33, 0x7ffc, 0xd12c0425u, 0x4894f2a4u },
    { M06, 43, 0x2ffc, 0x00000000u, 0xb6d9b7cfu },
    { M09, 18, 0x2ffc, 0x00000000u, 0xb6d9b7cfu },
    { M09, 58, 0x2ffc, 0x00000000u, 0xb6d9b7cfu },
    { M09, 78, 0x2ffc, 0x00000000u, 0xb6d9b7cfu },
};
#undef FDAT
#undef M06
#undef M09
#define JAPAN_FIXES (int)(sizeof japan / sizeof japan[0])

typedef struct {
    unsigned int lba, at; /* the sector and where in its data */
    unsigned int was, now;
} Place;

static Place places[JAPAN_FIXES]; /* (the longest table's) */
static int place_count;

const PortDiscFix *port_disc_fixes_of(const PortDiscRelease *release, int *count) {
    if (release->language == PORT_LANGUAGE_JAPANESE) {
        *count = JAPAN_FIXES;
        return japan;
    }
    *count = 0;
    return NULL;
}

static unsigned int word_at(const unsigned char *p) {
    return p[0] | (unsigned int)p[1] << 8 | (unsigned int)p[2] << 16 | (unsigned int)p[3] << 24;
}

/* a sector's data just read (port_disc_correct) */
static void correct(unsigned int lba, unsigned char data[SECTOR_BYTES]) {
    int i, k;

    for (i = 0; i < place_count; i++) {
        unsigned char *p = data + places[i].at;

        if (places[i].lba != lba || word_at(p) != places[i].was) {
            continue;
        }
        for (k = 0; k < 4; k++) {
            p[k] = (unsigned char)(places[i].now >> (k * 8));
        }
    }
}

/* the archive's table (u16 count, u16 first sectors[count + 1]) says where the fix is; 0 when it is there */
static int find_place(const PortDiscFix *fix, Place *out) {
    unsigned char raw[2340];
    const unsigned char *table = raw + SECTOR_DATA;
    unsigned int lba, size, first, end;

    if (port_disc_find(fix->archive, &lba, &size) != 0 || port_disc_read_raw(lba, raw) != 0 ||
        fix->member >= (unsigned int)(table[0] | table[1] << 8) || 2 + (fix->member + 2) * 2 > SECTOR_BYTES) {
        return -1;
    }
    table += 2 + fix->member * 2;
    first = (unsigned int)(table[0] | table[1] << 8);
    end = (unsigned int)(table[2] | table[3] << 8);
    if (end < first || fix->offset / SECTOR_BYTES >= end - first || end > size / SECTOR_BYTES ||
        fix->offset % SECTOR_BYTES > SECTOR_BYTES - 4) {
        return -1;
    }
    out->lba = lba + first + fix->offset / SECTOR_BYTES;
    out->at = fix->offset % SECTOR_BYTES;
    out->was = fix->was;
    out->now = fix->now;
    return 0;
}

int port_disc_fixes_start(void) {
    int count, i;
    const PortDiscFix *fixes = port_disc_fixes_of(port_disc_release(), &count);

    place_count = 0;
    port_disc_correct(NULL);
    for (i = 0; i < count; i++) {
        if (find_place(&fixes[i], &places[i]) != 0) {
            port_log("[disc] %s has no member %u to fix\n", fixes[i].archive, fixes[i].member);
            return -1;
        }
    }
    if (count == 0) {
        return 0;
    }
    place_count = count;
    port_disc_correct(correct);
    port_log("[disc] %d words of the data as in North America's release\n", count);
    return count;
}
