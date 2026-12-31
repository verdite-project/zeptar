/* Which moments of a talk pass quickly (port/include/port/quick_interactions.h) */
#include <port/quick_interactions.h>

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
