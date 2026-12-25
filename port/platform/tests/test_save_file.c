/* A save's file (port/platform/save_file.c): written and read back; one with any byte of the game's data changed is
 * refused (the game would take the item ids, the area and the timers in it as they are); a file from before the hash is
 * read. test_save_file FOLDER */
#include <stdio.h>
#include <string.h>

#include "../save_file.h"

int render_thumbnail(void) {
    return -1;
}

void port_log(const char *format, ...) {
    (void)format;
}

static int failures;

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                                     \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

#define IMAGE 0x1d88

static void change(const char *path, long at, int count, int value) {
    FILE *f = fopen(path, "rb+");

    if (f != NULL) {
        fseek(f, at, SEEK_SET);
        while (count-- > 0) {
            fputc(value, f);
        }
        fclose(f);
    }
}

int main(int argc, char **argv) {
    static unsigned char image[IMAGE], back[SAVE_FILE_IMAGE_MAX];
    static const long places[] = { 0, 4, 0x1870, IMAGE - 1 };
    SaveFileHeader head, got;
    PortQuickInfo info;
    char path[1000];
    size_t i;

    if (argc < 2) {
        return 1;
    }
    snprintf(path, sizeof path, "%s/save_file_test.stsave", argv[1]);
    memset(&info, 0, sizeof info);
    for (i = 0; i < IMAGE; i++) {
        image[i] = (unsigned char)(i * 7);
    }
    save_file_header(&head, SAVE_KIND_MANUAL, IMAGE, &info, 5);
    CHECK(save_file_write(path, &head, image, "kept by a mod"));
    CHECK(save_file_read(path, &got, back, sizeof back) && got.kind == SAVE_KIND_MANUAL && got.image_size == IMAGE);
    CHECK(memcmp(image, back, IMAGE) == 0);
    for (i = 0; i < sizeof places / sizeof places[0]; i++) {
        CHECK(save_file_write(path, &head, image, NULL));
        change(path, (long)sizeof head + places[i], 1, image[places[i]] ^ 0x40);
        CHECK(!save_file_read(path, &got, back, sizeof back));
        CHECK(save_file_read(path, &got, NULL, SAVE_FILE_IMAGE_MAX)); /* (the header alone) */
    }
    change(path, (long)sizeof head - 12, 12, 0); /* a file from before the hash: nothing after `kind` */
    CHECK(save_file_read(path, &got, back, sizeof back));
    remove(path);
    printf("%s\n", failures ? "save file test FAILED" : "save file test passed");
    return failures ? 1 : 0;
}
