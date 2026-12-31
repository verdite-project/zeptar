/*
 * The releases' table, SYSTEM.CNF and the fixes (port/include/port/disc_release.h, disc_fixes.h) on a made-up disc of
 * a few files: each fix is made to the words it expects and to no other, and an archive that lacks one stops them all.
 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <port/disc.h>
#include <port/disc_fixes.h>
#include <port/host.h>

static int failures;

#define CHECK(cond)                                                                                                \
    do {                                                                                                           \
        if (!(cond)) {                                                                                             \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                                 \
            failures++;                                                                                            \
        }                                                                                                          \
    } while (0)

/* ---- The disc -------------------------------------------------------------------------------- */

#define SECTOR 2048u
#define CNF_LBA 20u
#define ARCHIVE_LBA 1000u /* each archive 100000 sectors on */
#define ARCHIVE_STEP 100000u
#define MEMBER_SECTORS 40u
#define MEMBERS 1000u

static const char *cnf;
static unsigned int members; /* that every archive has */
static PortDiscCorrect corrections;

void port_log(const char *format, ...) {
    (void)format;
}

int port_disc_find(const char *path, unsigned int *lba, unsigned int *size) {
    static const char *const archives[] = { "\\ST\\COM\\FDAT.T", "\\ST\\CHR0\\M06.T", "\\ST\\CHR0\\M09.T" };
    unsigned int i;

    if (strncmp(path, "\\SYSTEM.CNF", 11) == 0 && cnf != NULL) {
        *lba = CNF_LBA;
        *size = (unsigned int)strlen(cnf);
        return 0;
    }
    for (i = 0; i < 3; i++) {
        if (strcmp(path, archives[i]) == 0) {
            *lba = ARCHIVE_LBA + i * ARCHIVE_STEP;
            *size = 0xffffu * SECTOR;
            return 0;
        }
    }
    return -1;
}

int port_disc_read_raw(unsigned int lba, unsigned char out[2340]) {
    unsigned int i;

    memset(out, 0, 2340);
    if (lba == CNF_LBA) {
        memcpy(out + 12, cnf, strlen(cnf));
        return 0;
    }
    if ((lba - ARCHIVE_LBA) % ARCHIVE_STEP == 0) {
        out[12] = (unsigned char)members;
        out[13] = (unsigned char)(members >> 8);
        for (i = 0; i <= members && 14 + i * 2 + 1 < 12 + SECTOR; i++) {
            unsigned int first = 1 + i * MEMBER_SECTORS;

            out[14 + i * 2] = (unsigned char)first;
            out[15 + i * 2] = (unsigned char)(first >> 8);
        }
    }
    return 0;
}

void port_disc_correct(PortDiscCorrect made) {
    corrections = made;
}

/* ---- Checks ---------------------------------------------------------------------------------- */

static int boots(const char *text, const char *wanted) {
    char out[64] = "";
    int found = port_disc_boot_program(text, (unsigned int)strlen(text), out, sizeof out);

    return wanted == NULL ? found != 0 : found == 0 && strcmp(out, wanted) == 0;
}

static void boot_programs(void) {
    char small[8];

    CHECK(boots("BOOT = cdrom:\\SLUS_008.63;1\r\nTCB = 4\r\n", "SLUS_008.63"));
    CHECK(boots("TCB = 4\nBOOT=cdrom:SLPS_014.20;1", "SLPS_014.20"));
    CHECK(boots("", NULL) && boots("BOOT", NULL) && boots("BOOT = cdrom:", NULL) && boots("BOOT = cdrom:\\;1", NULL));
    CHECK(port_disc_boot_program("BOOT = cdrom:\\SLUS_008.63;1", 27, small, sizeof small) != 0);
    CHECK(port_disc_release_by_boot("SLUS_999.99") == NULL && port_disc_release_at(-1) == NULL && port_disc_release_at(99) == NULL);
}

static void open_discs(void) {
    cnf = "BOOT = cdrom:\\SLPS_014.20;1\r\n";
    CHECK(port_disc_release_read() == 0 && port_disc_release()->language == PORT_LANGUAGE_JAPANESE);
    CHECK(port_disc_release_mark() != 0);
    cnf = "BOOT = cdrom:\\SLUS_999.99;1\r\n";
    CHECK(port_disc_release_read() == -1 && port_disc_release() == port_disc_release_at(0));
    cnf = NULL;
    CHECK(port_disc_release_read() == -1);
    cnf = "BOOT = cdrom:\\SLUS_008.63;1\r\n";
    CHECK(port_disc_release_read() == 0 && port_disc_release_mark() == 0);
}

static unsigned int word_of(const unsigned char *p) {
    return p[0] | (unsigned int)p[1] << 8 | (unsigned int)p[2] << 16 | (unsigned int)p[3] << 24;
}

static void put_word(unsigned char *p, unsigned int value) {
    int k;

    for (k = 0; k < 4; k++) {
        p[k] = (unsigned char)(value >> (k * 8));
    }
}

static void fixes(void) {
    int count, i;
    const PortDiscFix *all;

    port_disc_release_use(port_disc_release_at(0));
    CHECK(port_disc_fixes_start() == 0 && corrections == NULL);
    port_disc_release_use(port_disc_release_by_boot("SLPS_014.20"));
    all = port_disc_fixes_of(port_disc_release(), &count);
    members = 10; /* (FDAT has not the ones to fix) */
    CHECK(port_disc_fixes_start() == -1 && corrections == NULL);
    members = MEMBERS;
    CHECK(count > 0 && port_disc_fixes_start() == count && corrections != NULL);
    for (i = 0; i < count && corrections != NULL; i++) {
        const unsigned int archive = strcmp(all[i].archive, "\\ST\\COM\\FDAT.T") == 0  ? 0
                                     : strcmp(all[i].archive, "\\ST\\CHR0\\M06.T") == 0 ? 1
                                                                                        : 2;
        const unsigned int lba = ARCHIVE_LBA + archive * ARCHIVE_STEP + 1 + all[i].member * MEMBER_SECTORS + all[i].offset / SECTOR;
        unsigned char data[SECTOR], before[SECTOR];
        unsigned char *word = data + all[i].offset % SECTOR;

        CHECK(all[i].offset % 4 == 0 && all[i].was != all[i].now);
        memset(data, 0x5a, sizeof data);
        put_word(word, all[i].was);
        memcpy(before, data, sizeof data);
        corrections(lba + 1, data);
        CHECK(word_of(word) == all[i].was); /* another sector's */
        corrections(lba, data);
        CHECK(word_of(word) == all[i].now);
        put_word(word, all[i].was);
        CHECK(memcmp(data, before, sizeof data) == 0);
        put_word(word, 0x12345678);
        corrections(lba, data);
        CHECK(word_of(word) == 0x12345678); /* a disc changed by hand */
    }
}

int main(void) {
    boot_programs();
    open_discs();
    fixes();
    printf("disc release: %s\n", failures == 0 ? "ok" : "FAILED");
    return failures != 0;
}
