/* The boot movies' skip (port/sdk/intro_skip.c): STR.EXE's AGETEC movie, the logo between the
 * movies, the held press kept from the game, and no skip outside STR.EXE. */
#include <stdio.h>

#include "../intro_skip.h"

#define START (1u << 3)
#define CROSS (1u << 14)
#define UP (1u << 4)

static int failures;

static void check(int ok, const char *what) { if (!ok) {
        printf("FAIL: %s\n", what);
        failures++;
    }
}

int main(void) {
    /* AGETEC: a press during the movie ends it at the next frame, once */
    intro_skip_program(0);
    intro_skip_stream_set();
    check(intro_skip_buttons(0) == 0, "nothing held");
    check(!intro_skip_take_stream_end(), "no skip without a press");
    check(intro_skip_buttons(START | UP) == UP, "the skip press is kept from the game");
    check(!intro_skip_fast_forward(), "no fast forward in a movie");
    check(intro_skip_take_stream_end(), "the press ends the movie");
    check(!intro_skip_take_stream_end(), "once");
    check(intro_skip_buttons(START) == 0, "still kept while held");
    intro_skip_stream_unset();

    /* the logo: the held press does not skip it; a new one does, until the next movie */
    check(!intro_skip_fast_forward(), "a held press does not skip the logo");
    check(intro_skip_buttons(0) == 0, "released");
    check(intro_skip_buttons(CROSS) == 0, "CROSS skips too, and is kept from the game");
    check(intro_skip_fast_forward(), "the logo passes");
    check(intro_skip_fast_forward(), "until the next movie");
    intro_skip_stream_set();
    check(!intro_skip_fast_forward(), "OPEN plays");
    check(!intro_skip_take_stream_end(), "the logo's press does not end OPEN");
    check(intro_skip_buttons(CROSS) == 0, "still kept while held into OPEN");
    check(intro_skip_buttons(0) == 0, "released");
    check(intro_skip_buttons(START) == 0, "a new press in OPEN");
    intro_skip_stream_unset();
    check(!intro_skip_fast_forward(), "a press the movie did not take is dropped at its end");

    /* other programs: buttons pass, a press held from STR.EXE stays kept until released */
    intro_skip_program(1);
    check(intro_skip_buttons(START) == 0, "the skip press is still kept on the title");
    check(intro_skip_buttons(0) == 0, "released");
    check(intro_skip_buttons(START) == START, "a new press reaches the title");
    check(!intro_skip_fast_forward(), "no skip outside STR.EXE");
    intro_skip_stream_set();
    check(!intro_skip_take_stream_end(), "no movie skip outside STR.EXE");
    intro_skip_stream_unset();

    if (failures == 0) {
        printf("intro_skip: ok\n");
    }
    return failures != 0;
}
