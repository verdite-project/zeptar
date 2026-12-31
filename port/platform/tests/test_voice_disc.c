/*
 * The disc image's reader and the voice disc (port/include/port/disc_image.h, voice_disc.h) on two small made-up discs
 * of both releases: whose files are found, whose sectors are read, and which images are refused.
 *
 *   st_voice_disc_test FOLDER                     (FOLDER: where the images are written)
 *   st_voice_disc_test --discs MAIN VOICES        two real ones
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <port/disc.h>
#include <port/disc_check.h>
#include <port/disc_image.h>
#include <port/host.h>
#include <port/voice_disc.h>

static int failures;

#define CHECK(cond)                                                                                                \
    do {                                                                                                           \
        if (!(cond)) {                                                                                             \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                                 \
            failures++;                                                                                            \
        }                                                                                                          \
    } while (0)

void port_log(const char *format, ...) {
    (void)format;
}

/* ---- A made-up disc ----------------------------------------------------------------------------- */

#define SECTORS 64u
#define DATA 24u /* a raw sector's data */

typedef struct {
    unsigned char sectors[SECTORS][2352];
} Disc;

static void put32(unsigned char *p, unsigned int value) {
    int k;

    for (k = 0; k < 4; k++) {
        p[k] = (unsigned char)(value >> (k * 8));
    }
}

/* a record of the folder in sector `folder`, after those it has */
static void add_entry(Disc *d, unsigned int folder, const char *name, unsigned int lba, unsigned int size, int is_folder) {
    unsigned char *at = d->sectors[folder] + DATA;
    const size_t length = strlen(name);

    while (*at != 0) {
        at += *at;
    }
    at[0] = (unsigned char)(33 + length + (length % 2 == 0));
    put32(at + 2, lba);
    put32(at + 10, size);
    at[25] = is_folder ? 2 : 0;
    at[32] = (unsigned char)length;
    memcpy(at + 33, name, length);
}

/* a release's disc: its voices from sector `voices` on, two files of 3 sectors, and each sector's first byte `mark` */
static void make_disc(Disc *d, const char *boot, unsigned int voices, unsigned char mark) {
    enum { ROOT = 20, ST, COM, XA0, XA1, CNF, FDAT };
    unsigned int i;
    int n;

    memset(d, 0, sizeof *d);
    for (i = 30; i < SECTORS; i++) {
        d->sectors[i][DATA] = mark;
        d->sectors[i][DATA + 1] = (unsigned char)i;
    }
    d->sectors[16][DATA] = 1;
    memcpy(d->sectors[16] + DATA + 1, "CD001", 5);
    put32(d->sectors[16] + DATA + 156 + 2, ROOT);
    put32(d->sectors[16] + DATA + 156 + 10, 2048);
    n = snprintf((char *)d->sectors[CNF] + DATA, 64, "BOOT = cdrom:\\%s;1\r\n", boot);
    add_entry(d, ROOT, "SYSTEM.CNF;1", CNF, (unsigned int)n, 0);
    add_entry(d, ROOT, "ST", ST, 2048, 1);
    add_entry(d, ST, "COM", COM, 2048, 1);
    add_entry(d, ST, "XA0", XA0, 2048, 1);
    add_entry(d, ST, "XA1", XA1, 2048, 1);
    add_entry(d, COM, "FDAT.T;1", FDAT, 2048, 0);
    add_entry(d, XA0, "HAM.XA;1", voices, 3 * 2048, 0);
    add_entry(d, XA1, "30600.XA;1", voices + 3, 3 * 2048, 0);
}

static void write_image(const char *path, const Disc *d, unsigned int from, unsigned int bytes) {
    FILE *f = fopen(path, "wb");
    unsigned int i;

    CHECK(f != NULL);
    for (i = 0; f != NULL && i < SECTORS; i++) {
        CHECK(fwrite(d->sectors[i] + from, 1, bytes, f) == bytes);
    }
    CHECK(f == NULL || fclose(f) == 0);
}

/* ---- Checks ------------------------------------------------------------------------------------- */

static int refused(const char *path, const char *with) {
    char why[512] = "";

    return port_voice_disc_open(path, why, sizeof why) != 0 && strstr(why, with) != NULL &&
           port_voice_disc_release() == NULL && port_disc_end() == port_disc_sectors();
}

/* the first two bytes of the sector `at` in the file at `path` */
static int holds(const char *path, unsigned int at, unsigned char mark, unsigned char number) {
    unsigned char raw[2340];
    unsigned int lba, size;

    return port_disc_find(path, &lba, &size) == 0 && port_disc_read_raw(lba + at, raw) == 0 && raw[12] == mark &&
           raw[13] == number;
}

static int over_find(const char *path, unsigned int *lba, unsigned int *size) {
    (void)path;
    (void)lba;
    (void)size;
    return 0;
}

static int over_sector(unsigned int lba, const unsigned char **data, unsigned int *disc_lba) {
    static const unsigned char bytes[2048] = { 'M' };

    (void)disc_lba;
    *data = bytes;
    return lba == port_disc_end();
}

static void made_up(const char *folder) {
    static Disc usa, japan;
    static const PortDiscOver over = { over_find, over_sector };
    char us[600], jp[600], iso[600], silent[600], why[512];
    unsigned char raw[2340];
    unsigned int lba, size;

    snprintf(us, sizeof us, "%s/us.bin", folder);
    snprintf(jp, sizeof jp, "%s/jp.bin", folder);
    snprintf(iso, sizeof iso, "%s/jp.iso", folder);
    snprintf(silent, sizeof silent, "%s/silent.bin", folder);
    make_disc(&usa, "SLUS_008.63", 40, 'U');
    make_disc(&japan, "SLPS_014.20", 50, 'J');
    write_image(us, &usa, 0, 2352);
    write_image(jp, &japan, 0, 2352);
    write_image(iso, &japan, DATA, 2048);
    make_disc(&japan, "SLPS_014.20", SECTORS - 2, 'J'); /* (cut off within its voices) */
    write_image(silent, &japan, 0, 2352);

    CHECK(port_disc_check(us, why, sizeof why) == 0 && port_disc_release_read() == 0);
    CHECK(port_disc_end() == SECTORS && port_voice_disc_mark() == 0);
    CHECK(holds("\\ST\\XA0\\HAM.XA;1", 2, 'U', 42));
    CHECK(refused(us, "same release as the game's disc (SLUS-00863)"));
    CHECK(refused(iso, ".iso has no voices"));
    CHECK(refused(silent, "no voices"));
    CHECK(refused("", "No disc"));
    CHECK(refused(folder, "Unsupported file") || refused(folder, "cannot be opened"));

    CHECK(port_voice_disc_open(jp, why, sizeof why) == 0);
    CHECK(port_voice_disc_release() == port_disc_release_by_boot("SLPS_014.20") && port_voice_disc_mark() != 0);
    CHECK(port_disc_release() == port_disc_release_at(0));
    CHECK(port_disc_sectors() == SECTORS && port_disc_end() == SECTORS + 6);
    CHECK(holds("\\ST\\XA0\\HAM.XA;1", 0, 'J', 50) && holds("\\st\\xa1\\30600.XA;1", 2, 'J', 55));
    CHECK(port_disc_find("\\ST\\XA0\\HAM.XA;1", &lba, &size) == 0 && lba == SECTORS && size == 3 * 2048);
    CHECK(port_disc_find("\\ST\\XA0\\NONE.XA;1", &lba, &size) != 0);
    CHECK(port_disc_find("\\ST\\COM\\FDAT.T", &lba, &size) == 0 && lba < SECTORS);
    CHECK(port_disc_read_raw(SECTORS + 1, raw) == 0 && raw[0] == 0x00 && raw[1] == 0x02 && raw[2] == 0x65); /* its place now */
    CHECK(port_disc_read_raw(45, raw) == 0 && raw[12] == 'U');
    CHECK(port_disc_read_raw(SECTORS + 6, raw) != 0);
    port_disc_put_over(&over); /* the mods' sectors come after the voices */
    CHECK(port_disc_read_raw(SECTORS + 6, raw) == 0 && raw[12] == 'M');
    CHECK(port_disc_read_raw(SECTORS + 5, raw) == 0 && raw[12] == 'J');
    port_disc_put_over(NULL);

    port_voice_disc_close();
    CHECK(port_disc_end() == SECTORS && port_voice_disc_mark() == 0 && holds("\\ST\\XA0\\HAM.XA;1", 0, 'U', 40));
}

static void remembered(void) {
    char out[64];

    CHECK(port_voice_disc_remember(NULL) == 0 && port_voice_disc_remembered(out, sizeof out) != 0);
    CHECK(port_voice_disc_remember("/discs/jp.cue") == 0);
    CHECK(port_voice_disc_remembered(out, sizeof out) == 0 && strcmp(out, "/discs/jp.cue") == 0);
    CHECK(port_voice_disc_remember(NULL) == 0 && port_voice_disc_remembered(out, sizeof out) != 0);
}

/* every voice of the game on the added sectors, as an XA's sector */
static void real(const char *main_disc, const char *voices) {
    static const char *const some[] = { "\\ST\\XA0\\HAM.XA;1", "\\ST\\XA0\\SHOP0.XA;1", "\\ST\\XA1\\30600.XA;1" };
    unsigned int before[PORT_VOICE_FILES][PORT_VOICE_CHANNELS] = { { 0 } };
    unsigned int after[PORT_VOICE_FILES][PORT_VOICE_CHANNELS] = { { 0 } };
    char why[512] = "";
    unsigned int i, lba, size;
    int had, has;

    CHECK(port_disc_check(main_disc, why, sizeof why) == 0 && port_disc_release_read() == 0);
    had = port_voice_lengths(before);
    CHECK(port_voice_disc_open(voices, why, sizeof why) == 0);
    printf("%s\n", why);
    has = port_voice_lengths(after);
    CHECK(had + has == 1); /* (one of the two releases' is the program's own) */
    CHECK(port_disc_end() > port_disc_sectors() && port_disc_end() < PORT_DISC_EMPTY_SECTOR);
    for (i = 0; i < sizeof some / sizeof some[0]; i++) {
        unsigned char raw[2340];

        CHECK(port_disc_find(some[i], &lba, &size) == 0 && lba >= port_disc_sectors() &&
              lba + size / 2048 <= port_disc_end());
        CHECK(port_disc_read_raw(lba, raw) == 0 && (raw[6] & 0x04) != 0); /* submode: audio */
    }
}

int main(int argc, char **argv) {
    if (argc == 4 && strcmp(argv[1], "--discs") == 0) {
        real(argv[2], argv[3]);
    } else if (argc == 2) {
        made_up(argv[1]);
        remembered();
    } else {
        return 2;
    }
    port_voice_disc_close();
    printf("voice disc: %s\n", failures == 0 ? "ok" : "FAILED");
    return failures != 0;
}
