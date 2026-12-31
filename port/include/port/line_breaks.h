/*
 * Where a line of Japanese may end: between any two of its characters, but no line begins with a full stop, a closing
 * bracket or a small kana, or ends with an opening bracket, and a word in katakana stays whole. Between Latin letters
 * only a space ends one. Pure. Any thread.
 */
#ifndef PORT_LINE_BREAKS_H
#define PORT_LINE_BREAKS_H

#include "utf8.h"

static inline int port_is_one_of(unsigned int character, const unsigned int *some, unsigned int count) {
    unsigned int i;

    for (i = 0; i < count; i++) {
        if (some[i] == character) {
            return 1;
        }
    }
    return 0;
}

/* (the middle dot, 0x30fb, parts two words) */
static inline int port_is_katakana(unsigned int character) {
    return character >= 0x30a1 && character <= 0x30fc && character != 0x30fb;
}

/* a line may end after `before` with `after` beginning the next one */
static inline int port_line_may_break(unsigned int before, unsigned int after) {
    static const unsigned int begins_none[] = {
        ')', ']', ',', '.', ':', ';', '!', '?', '%', '/',
        0x3001, 0x3002, 0x3005, 0x3009, 0x300b, 0x300d, 0x300f, 0x3011, /* 、。々〉》」』】 */
        0x3041, 0x3043, 0x3045, 0x3047, 0x3049, 0x3063, 0x3083, 0x3085, 0x3087, /* the small hiragana */
        0x30a1, 0x30a3, 0x30a5, 0x30a7, 0x30a9, 0x30c3, 0x30e3, 0x30e5, 0x30e7, 0x30fb, 0x30fc, /* katakana, ・ー */
        0xff01, 0xff05, 0xff09, 0xff0c, 0xff0e, 0xff0f, 0xff1a, 0xff1b, 0xff1f, /* ！％），．／：；？ */
    };
    static const unsigned int ends_none[] = { '(', '[', 0x3008, 0x300a, 0x300c, 0x300e, 0x3010, 0xff08, '+', '-' };

    if (!port_utf8_is_wide(before) && !port_utf8_is_wide(after)) {
        return 0;
    }
    if (port_is_katakana(before) && port_is_katakana(after)) {
        return 0;
    }
    return !port_is_one_of(after, begins_none, sizeof begins_none / sizeof begins_none[0]) &&
           !port_is_one_of(before, ends_none, sizeof ends_none / sizeof ends_none[0]);
}

#endif
