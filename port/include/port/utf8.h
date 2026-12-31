/*
 * UTF-8 a character at a time, for what draws the game's names (port/include/port/names.h): they are English or, with the
 * Japanese disc, kana and kanji. Pure. Any thread.
 */
#ifndef PORT_UTF8_H
#define PORT_UTF8_H

#ifdef __cplusplus
extern "C" {
#endif

/* The character at `s` and in *bytes how many bytes it takes, of at most `room` (at least 1); a byte that starts none
 * is a character of its own (U+FFFD) */
static inline unsigned int port_utf8_character(const char *s, unsigned int room, int *bytes) {
    const unsigned char *b = (const unsigned char *)s;
    unsigned int value = b[0], more = value >= 0xf0 ? 3 : value >= 0xe0 ? 2 : value >= 0xc0 ? 1 : 0, i;

    *bytes = 1;
    if (value < 0x80) {
        return value;
    }
    if (more == 0 || more >= room || value >= 0xf8) {
        return 0xfffd;
    }
    value &= 0x3fu >> more;
    for (i = 1; i <= more; i++) {
        if ((b[i] & 0xc0) != 0x80) {
            return 0xfffd;
        }
        value = value << 6 | (b[i] & 0x3fu);
    }
    *bytes = (int)more + 1;
    return value;
}

/* `character` as UTF-8 with its end mark; one of the first 65536 */
static inline void port_utf8_put(unsigned int character, char out[4]) {
    int at = 0;

    if (character < 0x80) {
        out[at++] = (char)character;
    } else if (character < 0x800) {
        out[at++] = (char)(0xc0 | character >> 6);
        out[at++] = (char)(0x80 | (character & 0x3f));
    } else {
        out[at++] = (char)(0xe0 | (character >> 12 & 15));
        out[at++] = (char)(0x80 | (character >> 6 & 0x3f));
        out[at++] = (char)(0x80 | (character & 0x3f));
    }
    out[at] = 0;
}

/* Kana, kanji and their signs: a line may break after any of them, not only at a space */
static inline int port_utf8_is_wide(unsigned int character) {
    return character >= 0x2e80 && character < 0xfffd;
}

#ifdef __cplusplus
}
#endif

#endif
