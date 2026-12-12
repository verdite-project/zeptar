/* The player menu's sound made ready to play (port/include/port/menu_sounds.h, menu_sound_finish): apart from
 * port/platform/menu_sound.c so its unit test (port/ui/tests/test_player_menu.cpp) needs nothing else. */
#include <port/menu_sounds.h>

int menu_sound_finish(short *frames, int count, int fade) {
    int i;

    while (count > 0 && frames[count * 2 - 2] == 0 && frames[count * 2 - 1] == 0) {
        count--;
    }
    if (fade > count) {
        fade = count;
    }
    for (i = 0; i < fade; i++) {
        int at = count - fade + i, left = fade - i;

        frames[at * 2] = (short)(frames[at * 2] * left / fade);
        frames[at * 2 + 1] = (short)(frames[at * 2 + 1] * left / fade);
    }
    return count;
}
