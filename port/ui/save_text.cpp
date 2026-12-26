// A save in words (port/ui/save_text.h)
#include "save_text.h"

#include <ctime>

extern "C" {
const char *automap_area_name(int area);
const char *automap_area_world(int area);
}

namespace player_menu {

static struct tm local_time(int64_t t) {
    const time_t at = time_t(t);
    const std::tm *p = std::localtime(&at);
    return p != nullptr ? *p : std::tm{};
}

// `t` on the day of `now` or the one before ("Today 21:14"), else in one of the two forms of strftime
static std::string day_and_time(int64_t t, int64_t now, const char *this_year, const char *before) {
    const struct tm a = local_time(t), n = local_time(now);
    const bool same_year = a.tm_year == n.tm_year;
    const bool yesterday = (same_year && a.tm_yday + 1 == n.tm_yday) ||
                           (a.tm_year + 1 == n.tm_year && n.tm_yday == 0 && a.tm_mon == 11 && a.tm_mday == 31);
    const char *form = same_year && a.tm_yday == n.tm_yday ? "Today %H:%M"
                       : yesterday                         ? "Yesterday %H:%M"
                       : same_year                         ? this_year
                                                           : before;
    char text[48];
    std::strftime(text, sizeof text, form, &a);
    return text;
}

std::string save_when(int64_t t) {
    return day_and_time(t, int64_t(std::time(nullptr)), "%Y-%m-%d %H:%M", "%Y-%m-%d %H:%M");
}

std::string save_when_short(int64_t t, int64_t now) {
    return day_and_time(t, now, "%m-%d %H:%M", "%Y-%m-%d");
}

SavePlace save_place_lines(int area) {
    if (area < 0) {
        return {"AN AREA OF A MOD", "THAT IS NOT ON"};
    }
    const char *world = automap_area_world(area), *name = automap_area_name(area);
    const std::string area_name = name != nullptr ? name : "";
    return world != nullptr ? SavePlace{world, area_name} : SavePlace{area_name, ""};
}

// the game's capitals as words ("FORGOTTEN REGION" "Forgotten Region", "SHOP (HEALING POTION)" "Shop (Healing
// Potion)"): each word's first letter kept, the rest small
static std::string words(const char *name) {
    std::string out = name != nullptr ? name : "";
    bool start = true;
    for (char &c : out) {
        bool letter = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
        if (letter && !start && c >= 'A' && c <= 'Z') {
            c = char(c - 'A' + 'a');
        }
        start = !letter && c != '\'';
    }
    return out;
}

// where a save was made: "Human World - Forgotten Region" (the world first; a place of no world, a shop, alone)
std::string save_place(int area) {
    if (area < 0) {
        return "An area of a mod that is not on";
    }
    std::string out;
    if (const char *world = automap_area_world(area)) {
        out = words(world) + " - ";
    }
    return out + words(automap_area_name(area));
}

} // namespace player_menu
