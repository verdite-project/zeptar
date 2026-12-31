/* The voice disc (port/include/port/voice_disc.h) */
#include <port/voice_disc.h>

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include <port/disc.h>
#include <port/disc_check.h>
#include <port/disc_image.h>
#include <port/host.h>

#define REMEMBERED "voice_disc.txt"
#define RAW_SECTOR 2352u /* (an .iso's 2048 leave out the voices' sectors) */

static const char *const voice_folders[] = { "\\ST\\XA0", "\\ST\\XA1" };
#define VOICE_FOLDERS (sizeof voice_folders / sizeof voice_folders[0])

static struct {
    PortDiscImage image;
    const PortDiscRelease *release; /* NULL: no voice disc */
    unsigned int first;             /* the voices' first sector on it */
    PortDiscAddition added;
} voices;

/* ---- Its files ---------------------------------------------------------------------------------- */

static int read_image(void *image, unsigned int lba, unsigned char out[2340]) {
    return port_disc_image_read(image, lba, out);
}

static const PortDiscSectors image_sectors = { read_image, &voices.image };

static int find_on_image(const char *path, unsigned int *lba, unsigned int *size) {
    return port_iso_find(&image_sectors, path, lba, size);
}

static int read_on_image(unsigned int lba, unsigned char out[2340]) {
    return port_disc_image_read(&voices.image, lba, out);
}

static const PortDiscFiles image_files = { find_on_image, read_on_image };

/* ---- What is added to the open disc -------------------------------------------------------------- */

/* `path` is a file in `folder` */
static int is_in(const char *path, const char *folder) {
    size_t i;

    for (i = 0; folder[i] != '\0'; i++) {
        if (toupper((unsigned char)path[i]) != folder[i]) {
            return 0;
        }
    }
    return path[i] == '\\';
}

static int find_voice(const char *path, unsigned int *lba, unsigned int *size) {
    unsigned int at, bytes, i;

    for (i = 0; i < VOICE_FOLDERS; i++) {
        if (!is_in(path, voice_folders[i])) {
            continue;
        }
        if (find_on_image(path, &at, &bytes) != 0 || at < voices.first || at - voices.first >= voices.added.sectors) {
            return 0;
        }
        *lba = at - voices.first;
        *size = bytes;
        return 1;
    }
    return 0;
}

static unsigned char to_bcd(unsigned int value) {
    return (unsigned char)(value / 10 << 4 | value % 10);
}

/* A sector's header says where it is on its disc: the game stops a voice by it (CdlGetlocL), so it gets the place the
 * sector has now */
static int read_voice(unsigned int lba, unsigned char out[2340]) {
    enum { FRAMES = 75, LEAD_IN = 150 };
    const unsigned int now = port_disc_sectors() + lba + LEAD_IN;

    if (port_disc_image_read(&voices.image, voices.first + lba, out) != 0) {
        return -1;
    }
    out[0] = to_bcd(now / FRAMES / 60);
    out[1] = to_bcd(now / FRAMES % 60);
    out[2] = to_bcd(now % FRAMES);
    return 0;
}

/* the sectors all the voices' files are in; 0 on success */
static int voices_extent(unsigned int *first, unsigned int *end) {
    unsigned int i;

    *first = 0xffffffffu;
    *end = 0;
    for (i = 0; i < VOICE_FOLDERS; i++) {
        unsigned int from, to;

        if (port_iso_folder_extent(&image_sectors, voice_folders[i], &from, &to) != 0) {
            return -1;
        }
        *first = from < *first ? from : *first;
        *end = to > *end ? to : *end;
    }
    return *end <= voices.image.sectors ? 0 : -1;
}

/* ---- Opening ------------------------------------------------------------------------------------- */

static void say_same_release(const PortDiscRelease *release, char *why, unsigned int why_size) {
    snprintf(why, why_size, "This is the same release as the game's disc (%s). Choose the other release.", release->serial);
}

/* the image at `path` open in voices.image, a disc whose voices can be heard: its release, or NULL and why */
static const PortDiscRelease *open_checked(const char *path, unsigned int *end, char *why, unsigned int why_size) {
    const PortDiscRelease *release;

    if (port_disc_check_file(path, why, why_size) != 0) {
        return NULL;
    }
    if (port_disc_image_open(&voices.image, path) != 0) {
        snprintf(why, why_size, "%s", port_disc_unreadable(path));
        return NULL;
    }
    release = port_disc_check_release(&image_files, why, why_size);
    if (release == NULL) {
        return NULL;
    }
    if (release == port_disc_release()) {
        say_same_release(release, why, why_size);
        return NULL;
    }
    if (voices.image.sector_bytes != RAW_SECTOR) {
        snprintf(why, why_size, "An .iso has no voices. Use a .bin/.cue disc image.");
        return NULL;
    }
    if (voices_extent(&voices.first, end) != 0) {
        snprintf(why, why_size, "The disc image is incomplete (no voices).");
        return NULL;
    }
    return release;
}

int port_voice_disc_open(const char *path, char *why, unsigned int why_size) {
    const PortDiscRelease *release;
    unsigned int end = 0;

    port_voice_disc_close();
    release = open_checked(path, &end, why, why_size);
    if (release == NULL) {
        port_disc_image_close(&voices.image);
        return -1;
    }
    voices.release = release;
    voices.added.sectors = end - voices.first;
    voices.added.find = find_voice;
    voices.added.read_raw = read_voice;
    port_disc_add(&voices.added);
    port_log("[disc] the voices are %s's: %u sectors after the disc's %u\n", release->serial, voices.added.sectors,
        port_disc_sectors());
    return 0;
}

void port_voice_disc_close(void) {
    port_disc_add(NULL);
    port_disc_image_close(&voices.image);
    voices.release = NULL;
}

const PortDiscRelease *port_voice_disc_release(void) {
    return voices.release;
}

int port_voice_lengths(unsigned int out[PORT_VOICE_FILES][PORT_VOICE_CHANNELS]) {
    static const PortDiscFiles open_disc = { port_disc_find, port_disc_read_raw };

    return voices.release != NULL ? port_disc_voice_lengths(&image_files, voices.release, out)
                                  : port_disc_voice_lengths(&open_disc, port_disc_release(), out);
}

unsigned int port_voice_disc_mark(void) {
    char text[64];
    int n;

    if (voices.release == NULL) {
        return 0;
    }
    n = snprintf(text, sizeof text, "voices %s", voices.release->serial);
    return port_disc_hash((const unsigned char *)text, (unsigned int)n);
}

int port_voice_disc_remembered(char *out, unsigned int size) {
    return port_disc_path_remembered(REMEMBERED, out, size);
}

int port_voice_disc_remember(const char *path) {
    return port_disc_path_remember(REMEMBERED, path);
}
