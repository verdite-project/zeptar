// The disc's words for the attributes, the elements and the kinds of damage, in the figures and the Guide; ours where the
// disc has none. Main thread.
#ifndef PORT_UI_STATS_NAMES_H
#define PORT_UI_STATS_NAMES_H

const char *attribute_short(int i);  // 0..13: STR .. SOL
const char *element_name(int e);     // 0..5: FIRE .. DARK
const char *damage_kind_name(int i); // 0..8: SLASH, SMASH, PIERCE, then the elements

#endif
