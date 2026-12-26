/*
 * The save files and their thumbnails (docs/SAVE_STATES.md, "Save slots"): the format a quick save (F2, .stquick) and
 * a manual save (a save point, .stsave) share, a PC header (save_file.h) in front of the game's own StSaveData image,
 * the bytes save_pack_data fills for the memory card. Any build reads either: the image is retail's layout.
 *
 * Thumbnails (.stthumb beside a save): the last picture presented in play, box-filtered to fit 256 x 144 at its
 * shape (192 x 144 for a 4:3 picture), kept raw (a 16-byte header, then RGBA8): no PNG decoder is needed to show it.
 */
#include "save_file.h"

#include <port/saves.h>
#include "mods_part.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <port/host.h>
#include <port/run_clock.h>

#include "../render/render.h"

#define V1_SIZE ((uint32_t)offsetof(SaveFileHeader, kind))

_Static_assert(offsetof(SaveFileHeader, kind) == 88, "a version 1 header is 88 bytes");
_Static_assert(sizeof(SaveFileHeader) == 104, "a version 2 header is 104 bytes");

/* FNV-1a, never 0 */
static uint32_t image_hash(const unsigned char *p, size_t size) {
    uint32_t hash = 2166136261u;
    size_t i;

    for (i = 0; i < size; i++) {
        hash = (hash ^ p[i]) * 16777619u;
    }
    return hash != 0 ? hash : 1;
}

int save_file_read(const char *path, SaveFileHeader *h, void *image, size_t max) {
    FILE *f = fopen(path, "rb");
    int ok;

    if (f == NULL) {
        return 0;
    }
    memset(h, 0, sizeof *h);
    ok = fread(h, V1_SIZE, 1, f) == 1 && memcmp(h->magic, SAVE_FILE_MAGIC, 8) == 0;
    if (ok && h->version == 1) {
        ok = h->header_size == V1_SIZE;
        h->kind = SAVE_KIND_QUICK;
    } else if (ok && h->version == SAVE_FILE_VERSION) {
        ok = h->header_size == sizeof *h && fread((char *)h + V1_SIZE, sizeof *h - V1_SIZE, 1, f) == 1;
    } else {
        ok = 0;
    }
    ok = ok && h->image_size <= max && h->image_size <= SAVE_FILE_IMAGE_MAX &&
         (image == NULL || fread(image, 1, h->image_size, f) == h->image_size);
    fclose(f);
    if (ok && image != NULL && h->image_hash != 0 && image_hash(image, h->image_size) != h->image_hash) {
        port_log("[saves] damaged, not read: %s\n", path);
        ok = 0;
    }
    return ok;
}

void save_file_header(SaveFileHeader *h, int kind, int size, const PortQuickInfo *info, uint64_t build_id) {
    memset(h, 0, sizeof *h);
    memcpy(h->magic, SAVE_FILE_MAGIC, 8);
    h->version = SAVE_FILE_VERSION;
    h->header_size = sizeof *h;
    h->image_size = (uint32_t)size;
    h->time = port_run_time();
    h->build_id = build_id;
    h->info = *info;
    h->kind = (uint32_t)kind;
}

int save_file_write(const char *path, const SaveFileHeader *h, const void *image, const char *mods) {
    SaveFileHeader head = *h;
    char tmp[1100];
    FILE *f;
    int ok;

    head.image_hash = image_hash(image, h->image_size);
    snprintf(tmp, sizeof tmp, "%s.part", path);
    f = fopen(tmp, "wb");
    ok = f != NULL && fwrite(&head, sizeof head, 1, f) == 1 && fwrite(image, 1, h->image_size, f) == h->image_size &&
         mods_part_write(f, mods);
    if (f != NULL && fclose(f) != 0) {
        ok = 0;
    }
    if (!ok) {
        remove(tmp);
        return 0;
    }
    remove(path);
    if (rename(tmp, path) != 0) {
        remove(tmp);
        return 0;
    }
    return 1;
}

void save_file_sidecar(char *out, size_t size, const char *path, const char *ext) {
    size_t n = strlen(path);

    if (n > 8 && strcmp(path + n - 8, ".stquick") == 0) {
        snprintf(out, size, "%.*s.%s", (int)(n - 8), path, ext);
    } else if (n > 7 && strcmp(path + n - 7, ".stsave") == 0) {
        snprintf(out, size, "%.*s.%s", (int)(n - 7), path, ext);
    } else {
        snprintf(out, size, "%s.%s", path, ext);
    }
}

static unsigned int le16(const unsigned char *p) {
    return (unsigned int)p[0] | (unsigned int)p[1] << 8;
}

void save_file_facts(const void *image, size_t size, SaveFileFacts *out) {
    const unsigned char *p = image;
    uint32_t flags;

    memset(out, 0, sizeof *out);
    if (size < 0x1804) {
        return;
    }
    /* StSaveData (decomp include/game/save/save.h): loaded_ids at 0x4, then from 0x17f4 play_seconds, hp, mp,
     * sp_total, creatures_killed, and items_found at 0x1802 */
    out->area = p[4];
    out->play_seconds = (int)(le16(p + 0x17f4) | le16(p + 0x17f6) << 16);
    out->hp = (int)le16(p + 0x17f8);
    out->mp = (int)le16(p + 0x17fa);
    out->sp_total = (int)le16(p + 0x17fc);
    out->kills = (int)le16(p + 0x17fe);
    out->items = p[0x1802];
    /* event_flags2 at 0x1450 (port/include/port/saves.h, "New Game+") */
    flags = le16(p + 0x1450) | (uint32_t)le16(p + 0x1452) << 16;
    out->cleared = (int)(flags >> PORT_CLEARED_BIT & 1);
    out->plus = (int)(flags >> PORT_NEW_GAME_PLUS_SHIFT);
}

/* ---- Thumbnails ------------------------------------------------------------------------------------------------- */
static unsigned char thumb[THUMB_W * THUMB_H * 4];
static int thumb_w, thumb_h; /* 0: none kept */

int save_thumb_capture(void) {
    int w, h;
    size_t i, n;
    unsigned long sum = 0;

    thumb_w = thumb_h = 0;
    if (render_thumbnail(thumb, THUMB_W, THUMB_H, &w, &h) != 0) {
        port_log("[saves] no thumbnail: no picture to take it from\n");
        return 0;
    }
    n = (size_t)w * (size_t)h;
    for (i = 0; i < n; i++) {
        sum += (unsigned long)thumb[i * 4] + thumb[i * 4 + 1] + thumb[i * 4 + 2];
    }
    if (sum / (n * 3) < 2) {
        port_log("[saves] no thumbnail: the picture is black\n");
        return 0;
    }
    thumb_w = w;
    thumb_h = h;
    return 1;
}

const unsigned char *save_thumb_kept(int *w, int *h) {
    *w = thumb_w;
    *h = thumb_h;
    return thumb_w > 0 && thumb_h > 0 ? thumb : NULL;
}

void save_thumb_forget(void) {
    thumb_w = thumb_h = 0;
}

int save_thumb_write(const char *path) {
    unsigned char head[16];
    char tmp[1100];
    FILE *f;
    int ok;

    if (thumb_w == 0) {
        remove(path); /* (one left beside an earlier save in this place is not this one's) */
        return 0;
    }
    memset(head, 0, sizeof head);
    memcpy(head, "STTHUMB", 7);
    head[8] = (unsigned char)(thumb_w & 0xff);
    head[9] = (unsigned char)(thumb_w >> 8);
    head[10] = (unsigned char)(thumb_h & 0xff);
    head[11] = (unsigned char)(thumb_h >> 8);
    snprintf(tmp, sizeof tmp, "%s.part", path);
    f = fopen(tmp, "wb");
    ok = f != NULL && fwrite(head, sizeof head, 1, f) == 1 &&
         fwrite(thumb, 4, (size_t)thumb_w * (size_t)thumb_h, f) == (size_t)thumb_w * (size_t)thumb_h;
    if (f != NULL && fclose(f) != 0) {
        ok = 0;
    }
    remove(path);
    if (!ok || rename(tmp, path) != 0) {
        remove(tmp);
        port_log("[saves] cannot write %s\n", path);
        return 0;
    }
    port_log("[saves] thumbnail %dx%d: %s\n", thumb_w, thumb_h, path);
    return 1;
}

unsigned char *save_thumb_read(const char *path, int *w, int *h) {
    unsigned char head[16], *pixels = NULL;
    FILE *f = fopen(path, "rb");
    size_t n;

    if (f == NULL) {
        return NULL;
    }
    if (fread(head, sizeof head, 1, f) == 1 && memcmp(head, "STTHUMB", 7) == 0) {
        *w = (int)le16(head + 8);
        *h = (int)le16(head + 10);
        n = (size_t)*w * (size_t)*h;
        if (*w > 0 && *h > 0 && *w <= 1024 && *h <= 1024 && (pixels = malloc(n * 4)) != NULL &&
            fread(pixels, 4, n, f) != n) {
            free(pixels);
            pixels = NULL;
        }
    }
    fclose(f);
    return pixels;
}
