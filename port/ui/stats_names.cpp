// The figures' names: port/ui/stats_names.h
#include "stats_names.h"

extern "C" {
#include <port/names.h>
}

const char *attribute_short(int i) { // STR .. SOL (STAT.T member 1, 202..215)
    const char *s = st_names_message(1, 202 + i);
    static const char *const fallback[14] = {"STR", "SPD", "DEF", "BAL", "SLA", "SMH", "PIR",
                                             "SPR", "FOC", "HAM", "PUR", "PAR", "MEL", "SOL"};
    return s != nullptr && s[0] != 0 ? s : fallback[i];
}

const char *element_name(int e) { // FIRE .. DARK (member 0, 26..31)
    const char *s = st_names_message(0, 26 + e);
    static const char *const fallback[6] = {"Fire", "Cold", "Poison", "Acid", "Holy", "Dark"};
    return s != nullptr && s[0] != 0 ? s : fallback[e];
}

const char *damage_kind_name(int i) { // SLASH, SMASH, PIERCE (member 1, MSG_HI_ATTRIBUTES 14 + 4..6), then the elements
    if (i >= 3) {
        return element_name(i - 3);
    }
    const char *s = st_names_message(1, 14 + 4 + i);
    static const char *const fallback[3] = {"Slash", "Smash", "Pierce"};
    return s != nullptr && s[0] != 0 ? s : fallback[i];
}
