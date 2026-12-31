/* Which moments of a talk pass quickly, and which talks go on (port/include/port/quick_interactions.h) */
#include <stddef.h>

#include <port/quick_interactions.h>

/* The people whose lines follow on from each other, by voice, with how many do. A voice's later lines are for something else
 * (an attack on the speaker). Every other voice with several lines speaks them on events (docs/GAMEPLAY.md). */
static const struct {
    int voice;
    int lines;
} conversations[] = {
    { 0, 4 },  /* area 1, Cursed Region: the man by the altar */
    { 5, 3 },  /* area 11, Rotting Cavern: Auriel */
    { 21, 2 }, /* area 17, Screeching Area: the challenger */
    { 24, 2 }, /* area 10, Impure Pool Area: the one who gives an item */
    { 25, 2 }, /* area 10: Akryal */
    { 34, 2 }, /* area 26, Undead Layer: the challenger again */
};

PortTalkPace port_quick_talk_pace(int state, int is_sign, int skip_pressed) {
    switch (state) {
    case PORT_TALK_FADE_IN:
    case PORT_TALK_CARD_OUT:
    case PORT_TALK_FADE_OUT:
        return PORT_TALK_HURRIES;
    case PORT_TALK_CARD_IN: /* a line is heard meanwhile: nothing to wait for, unless it is being skipped */
        return is_sign || skip_pressed ? PORT_TALK_HURRIES : PORT_TALK_PLAYS;
    case PORT_TALK_CARD:
        return !is_sign && skip_pressed ? PORT_TALK_CUT : PORT_TALK_PLAYS;
    default:
        return PORT_TALK_PLAYS;
    }
}

int port_quick_talk_goes_on(int voice, int lines_spoken) {
    size_t i;

    for (i = 0; i < sizeof conversations / sizeof conversations[0]; i++) {
        if (conversations[i].voice == voice) {
            return lines_spoken > 0 && lines_spoken < conversations[i].lines;
        }
    }
    return 0;
}
