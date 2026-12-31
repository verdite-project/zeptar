/* The boot movies' skip (port/sdk/intro_skip.c): STR.EXE's AGETEC movie, the logo between the
 * movies, the held press kept from the game, and no skip outside STR.EXE. */
#include <stdio.h>

#include "../intro_skip.h"

#define START (1u << 3)
#define CROSS (1u << 14)
#define CIRCLE (1u << 13)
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
    check(intro_skip_stream_unset(), "skipped: its picture is to be cleared");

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
    check(!intro_skip_stream_unset(), "not skipped: it ran out");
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

    /* Back skips as Confirm does */
    intro_skip_buttons(0);
    intro_skip_program(0);
    intro_skip_stream_set();
    check(intro_skip_buttons(CIRCLE) == 0 && intro_skip_take_stream_end(), "CIRCLE ends a movie, kept from the game");
    check(intro_skip_stream_unset(), "CIRCLE's too");

    /* the title: Back reaches it as itself */
    intro_skip_buttons(0);
    intro_skip_program(1);
    check(intro_skip_buttons(CIRCLE) == CIRCLE, "CIRCLE on the title is CIRCLE");

    /* the opening text and the ending: any of the three is START, for a few vblanks; the press held into the program
     * after is kept from it */
    for (int program = 2; program <= 4; program += 2) {
        unsigned int presses[3] = { START, CROSS, CIRCLE };

        for (int i = 0; i < 3; i++) {
            int n;

            intro_skip_program(1);
            intro_skip_buttons(presses[i]);
            intro_skip_program(program);
            check(intro_skip_buttons(presses[i]) == 0, "the press that started the program is kept from it");
            check(intro_skip_buttons(0) == 0, "released");
            check(intro_skip_buttons(presses[i]) == START, "a new press is START");
            for (n = 0; intro_skip_buttons(0) == START; n++) {
            }
            check(n == 7, "for 8 vblanks, let go or not");
            check(intro_skip_buttons(presses[i]) == START, "again");
            intro_skip_stream_unset();
            check(intro_skip_buttons(presses[i]) == 0, "not past the movie's end, though held");
            intro_skip_buttons(0);
        }
    }
    intro_skip_program(3);
    check(intro_skip_buttons(CROSS | UP) == (CROSS | UP), "play: every button as it is");

    /* a movie the disc has not: another plays in its place and ends with its first picture; the next plays on */
    intro_skip_buttons(0);
    intro_skip_program(0);
    intro_skip_absent_movie();
    intro_skip_stream_set();
    check(intro_skip_take_stream_end(), "the absent movie's stand-in ends");
    intro_skip_stream_unset();
    intro_skip_stream_set();
    check(!intro_skip_take_stream_end(), "the movie after it does not");
    intro_skip_stream_unset();

    if (failures == 0) {
        printf("intro_skip: ok\n");
    }
    return failures != 0;
}
