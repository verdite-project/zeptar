/* Which release the open disc is, and what is read off it for that (port/include/port/disc_release.h) */
#include <port/disc_release.h>

#include <string.h>

#include <port/disc.h>
#include <port/host.h>

#define SECTOR_BYTES 2048u
#define SECTOR_DATA 12u /* where port_disc_read_raw's bytes have the sector's data */
#define VOICE_BYTES (PORT_VOICE_FILES * PORT_VOICE_CHANNELS * 4u)

int port_disc_boot_program_read(char *out, unsigned int out_size) {
    unsigned char raw[2340];
    unsigned int lba, size;

    /* (its first sector: SYSTEM.CNF is a few dozen bytes) */
    if (port_disc_find("\\SYSTEM.CNF;1", &lba, &size) != 0 || port_disc_read_raw(lba, raw) != 0) {
        return -1;
    }
    size = size > SECTOR_BYTES ? SECTOR_BYTES : size;
    return port_disc_boot_program((const char *)raw + SECTOR_DATA, size, out, out_size) == 0 ? 0 : -2;
}

int port_disc_release_read(void) {
    char boot[64];
    const PortDiscRelease *found = NULL;

    if (port_disc_boot_program_read(boot, sizeof boot) == 0) {
        found = port_disc_release_by_boot(boot);
    }
    port_disc_release_use(found != NULL ? found : port_disc_release_at(0));
    if (found == NULL) {
        port_log("[disc] not a known release: played as %s\n", port_disc_release()->serial);
        return -1;
    }
    port_log("[disc] %s, the %s release\n", found->serial, found->region);
    return 0;
}

/* `size` bytes of a file at `at`; 0 when all were read */
static int read_part(const char *path, unsigned int at, unsigned char *out, unsigned int size) {
    unsigned int lba, file_size;

    if (port_disc_find(path, &lba, &file_size) != 0 || at > file_size || size > file_size - at) {
        return -1;
    }
    while (size > 0) {
        unsigned char raw[2340];
        unsigned int from = at % SECTOR_BYTES;
        unsigned int part = size < SECTOR_BYTES - from ? size : SECTOR_BYTES - from;

        if (port_disc_read_raw(lba + at / SECTOR_BYTES, raw) != 0) {
            return -1;
        }
        memcpy(out, raw + SECTOR_DATA + from, part);
        out += part;
        at += part;
        size -= part;
    }
    return 0;
}

int port_disc_voice_lengths(unsigned int out[PORT_VOICE_FILES][PORT_VOICE_CHANNELS]) {
    const PortDiscRelease *release = port_disc_release();
    unsigned char bytes[VOICE_BYTES];
    const unsigned char *b = bytes;
    int file, channel;

    if (release->voice_lengths_at == 0) {
        return 0;
    }
    if (read_part("\\ST.EXE", release->voice_lengths_at, bytes, sizeof bytes) != 0 ||
        port_disc_hash(bytes, sizeof bytes) != release->voice_lengths_hash) {
        port_log("[disc] the voices' lengths are not where %s has them: North America's are used\n", release->serial);
        return 0;
    }
    for (file = 0; file < PORT_VOICE_FILES; file++) {
        for (channel = 0; channel < PORT_VOICE_CHANNELS; channel++, b += 4) {
            out[file][channel] = b[0] | (unsigned int)b[1] << 8 | (unsigned int)b[2] << 16 | (unsigned int)b[3] << 24;
        }
    }
    return 1;
}
