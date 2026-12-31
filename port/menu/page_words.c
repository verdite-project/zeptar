/* Words on a page of the game's (port/include/port/page_words.h) */
#include <port/page_words.h>
#include <port/utf8.h>

typedef struct {
    int count;
    PortPageWords words[PORT_PAGE_WORDS_MOST];
} Frame;

static Frame frames[2];
static int shown; /* the frame shown; the other one is written */

void port_page_words_begin(void) {
    frames[!shown].count = 0;
}

static void add(PortWordsPlace place, int x, int y, int width, PortInk ink, const char *text) {
    Frame *frame = &frames[!shown];
    PortPageWords *words;
    int i, k, bytes;

    if (text == 0 || frame->count >= PORT_PAGE_WORDS_MOST) {
        return;
    }
    words = &frame->words[frame->count++];
    words->x = (short)x;
    words->y = (short)y;
    words->width = (short)width;
    words->place = (unsigned char)place;
    words->ink = (unsigned char)ink;
    for (i = 0; text[i] != 0; i += bytes) { /* (whole characters) */
        port_utf8_character(text + i, 4, &bytes);
        if (i + bytes > PORT_PAGE_WORDS_ROOM - 1) {
            break;
        }
        for (k = 0; k < bytes; k++) {
            words->text[i + k] = text[i + k];
        }
    }
    words->text[i] = 0;
}

void port_page_words(int x, int y, PortInk ink, const char *text) {
    add(PORT_WORDS_WHOLE, x, y, 0, ink, text);
}

void port_page_words_right(int right, int y, PortInk ink, const char *text) {
    add(PORT_WORDS_RIGHT, right, y, 0, ink, text);
}

void port_page_words_cut(int x, int y, int width, PortInk ink, const char *text) {
    add(PORT_WORDS_CUT, x, y, width, ink, text);
}

void port_page_words_passing(int x, int y, int width, PortInk ink, const char *text) {
    add(PORT_WORDS_PASSING, x, y, width, ink, text);
}

void port_page_words_end(void) {
    shown = !shown;
}

const PortPageWords *port_page_words_shown(int *count) {
    *count = frames[shown].count;
    return frames[shown].words;
}
