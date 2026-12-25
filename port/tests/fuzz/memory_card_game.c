/* What the game does with a memory card (decomp src/game/save/card.c), on port/sdk/card.c itself, for fuzz_memory_card:
 * the card is the target's image, in memory. */
#include "../../sdk/card.c"

PortOptions port_options;
unsigned int port_vblank_count;
static const unsigned char *given;

int port_card_file_read(int slot, unsigned char *image, unsigned int size) {
    (void)slot;
    memcpy(image, given, size);
    return 1;
}

int port_card_file_write(int slot, unsigned int offset, const unsigned char *data, unsigned int size) {
    (void)slot;
    if (offset > CARD_SIZE || size > CARD_SIZE - offset || data != cards[0].image + offset) {
        __builtin_trap(); /* a write past the card's file */
    }
    return 0;
}

void port_event_deliver(unsigned long desc, long spec) {
    (void)desc, (void)spec;
}

void port_stub_hit(const char *name) {
    (void)name;
}

#ifdef PORT_STATE_COMPARE /* (a normal build has it in port/replay.h) */
const PortTimingEvent *port_timing_main(char kind, const char *name, int a) {
    (void)kind, (void)name, (void)a;
    return NULL;
}
#endif

void fuzz_card_play(const unsigned char *image);
void fuzz_card_play(const unsigned char *image) {
    static unsigned char save[BLOCK_SIZE];
    struct DIRENTRY found[BLOCKS];
    char path[5 + NAME_MAX_LEN + 1] = "bu00:";
    int count = 0, wrote, i;
    long fd;

    memset(cards, 0, sizeof(cards));
    memset(card_files, 0, sizeof(card_files));
    port_options.card_paths[0] = "card";
    given = image;
    _card_info(0);
    _card_load(0);
    _card_clear(0);
    if (psx_firstfile("bu00:*", &found[0]) != NULL) {
        count = 1;
        while (count < BLOCKS && psx_nextfile(&found[count]) != NULL) {
            count++;
        }
    }
    for (i = 0; i < count; i++) {
        memcpy(path + 5, found[i].name, NAME_MAX_LEN);
        fd = psx_open(path, 1);
        psx_lseek(fd, 0, 0);
        psx_read(fd, save, sizeof(save));
        psx_lseek(fd, found[i].size - FRAME_SIZE, 0);
        psx_read(fd, save, FRAME_SIZE);
        psx_lseek(fd, 0x200, 0);
        psx_write(fd, save, 1024);
        psx_close(fd);
        port_card_take_save_event(&wrote, save);
    }
    fd = psx_open("bu00:BASLUS-00863FS_ST0", 1u << 16 | O_CREAT);
    psx_write(fd, save, sizeof(save));
    psx_close(fd);
    port_card_take_save_event(&wrote, save);
    for (i = 0; i < count; i++) {
        memcpy(path + 5, found[i].name, NAME_MAX_LEN);
        psx_delete(path);
    }
    psx_format("bu00:");
}
