/* Words on a page of the game's: shown whole frames at a time, cut to their room, never more than fit */
#include <stdio.h>
#include <string.h>

#include <port/page_words.h>

static int failures;

static void check(int ok, const char *what) {
    if (!ok) {
        printf("FAIL %s\n", what);
        failures++;
    }
}

int main(void) {
    const PortPageWords *words;
    char long_text[200];
    int count, i;

    port_page_words_begin();
    port_page_words(10, 20, PORT_INK_DIM, "HELMET");
    port_page_words_shown(&count);
    check(count == 0, "nothing shows before the frame's end");
    port_page_words_right(90, 20, PORT_INK_BAD, "2/15");
    port_page_words_end();
    words = port_page_words_shown(&count);
    check(count == 2 && strcmp(words[0].text, "HELMET") == 0 && words[0].x == 10 && words[0].ink == PORT_INK_DIM, "the first");
    check(count == 2 && words[1].place == PORT_WORDS_RIGHT && words[1].x == 90, "the second, by its right end");
    port_page_words_begin();
    port_page_words_shown(&count);
    check(count == 2, "the last frame's stay while the next is written");
    memset(long_text, 'A', sizeof long_text - 1);
    long_text[sizeof long_text - 1] = 0;
    port_page_words_cut(0, 0, 50, PORT_INK_TEXT, long_text);
    port_page_words_passing(0, 0, 50, PORT_INK_TEXT, NULL);
    for (i = 0; i < 2 * PORT_PAGE_WORDS_MOST; i++) {
        port_page_words(0, 0, PORT_INK_TEXT, "A");
    }
    port_page_words_end();
    words = port_page_words_shown(&count);
    check(count == PORT_PAGE_WORDS_MOST, "as many as there is room for");
    check(strlen(words[0].text) == PORT_PAGE_WORDS_ROOM - 1, "a long one is cut");
    check(strcmp(words[1].text, "A") == 0, "no text, no words");
    /* "AB" and one letter of three bytes over and over: none is cut in two */
    memset(long_text, 0, sizeof long_text);
    strcpy(long_text, "AB");
    for (i = 0; i < 40; i++) {
        memcpy(long_text + 2 + i * 3, "\xe3\x82\xa2", 3);
    }
    port_page_words_begin();
    port_page_words(0, 0, PORT_INK_TEXT, long_text);
    port_page_words_end();
    words = port_page_words_shown(&count);
    check(count == 1 && strlen(words[0].text) == 2 + (PORT_PAGE_WORDS_ROOM - 1 - 2) / 3 * 3, "cut after a whole letter");
    printf("page words: %s\n", failures == 0 ? "ok" : "FAILED");
    return failures != 0;
}
