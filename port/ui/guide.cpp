// The Guide's topics and their drawing (port/ui/guide.h)
#include "guide.h"

#include "ui_text.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

extern "C" {
#include <port/controls.h>
}

namespace {

// ---- The topics ---------------------------------------------------------------------------------------------------
// How the game runs, from the decomp (docs/STATS.md, "The game's formulas"; player_damage.c, player_hands.c,
// player_equipment.c). Our words. Ticks are the game's, 15 a second at Game Speed 100%. The panels' own facts: docs/STATS.md.
struct Topic {
    const char *id, *title;
    const char *const *lines;
    int count;
};

const char *const stats_panels[] = {
    "= Extra pages on the item screens show figures the game keeps hidden.",
    "# Where They Show",
    "- Equip screen, equip info and arrange lists",
    "- Shops and picked-up items",
    "- Soul Pod screen and creature book",
    "# Keys",
    "|! Action | Key",
    "| Show the next page of figures | {K:stats}",
    "On the equip screen the figures change in place. Elsewhere they open over the list, and Back closes them.",
    "# Settings",
    "- Interface > Item Screens turns each part on or off.",
};

const char *const attributes[] = {
    "= Each point raises max HP or max MP. Most attributes also raise another stat.",
    "|! Attribute | Max HP / MP | Also raises",
    "| {A0} | *HP +5* | -",
    "| {A1} | HP +1 | Swing and bow speed",
    "| {A2} | HP +1 | Defense",
    "| {A3} | HP +1 | Impact resistance",
    "| {A4}, {A5}, {A6} | HP +1 | -",
    "| {A7} | *MP +5* | -",
    "| {A8} | MP +1 | Magic speed (shown only)",
    "| {A9} | MP +1 | Magic defense",
    "| {A10} | MP +1 | Recovery",
    "| {A11} | MP +1 | {E0} and {E1} defense and spells",
    "| {A12} | MP +1 | {E2} and {E3} defense and spells, poison resistance",
    "| {A13} | MP +1 | {E4} and {E5} defense and spells, ailment resistance",
    "# Base Values",
    "- *Physical base* = max HP / 80. It raises attack, defense and ailment resistance.",
    "- *Magic base* = max MP / 80. It raises magic defense and spell levels.",
    "# Weapon Attributes",
    "- Points you place in {A4}, {A5} and {A6} add only max HP.",
    "- Weapon attack comes from these bonuses on your gear (Combat Stats).",
};

const char *const combat_stats[] = {
    "= Attack, defense and the other combat stats come from your bases, attributes and gear.",
    "|! Stat | Formula",
    "| {D0}, {D1}, {D2} attack | Physical base + the gear's bonus to that attribute / 2",
    "| Defense | Physical base + ({A2} - the shield's {A2}) / 4",
    "| Magic defense | Magic base + ({A9} - the shield's {A9}) / 4",
    "| Element defense | (Its attribute / 4 + the armor's element) / 7",
    "| Impact resistance | {A3} / 16 + 50",
    "| Recovery | {A10} / 16 + 50",
    "| Attack speed | {A1} / 8 + 100",
    "| Magic speed | {A8} / 8 + 100",
    "# Shield",
    "|! Action | Key",
    "| Raise the shield | {K:left_hand}",
    "- A raised shield adds its own defense and magic defense.",
    "- A raised shield with an element adds half its amount to that element defense.",
    "# Speed",
    "- Attack speed and magic speed are shown only. Nothing reads them.",
    "- {A1} itself makes swings and bow draws *1% faster per 16 points*.",
};

const char *const damage[] = {
    "= Each hit adds up 9 damage kinds, each weighed against the target's defense for that kind.",
    "# Your Hits",
    "- The 9 kinds are {D0}, {D1}, {D2} and the 6 elements.",
    "- For each kind, level L against the creature's weight R deals *L x 50000 / (R x (1000 - L))*.",
    "|! Modifier | Damage",
    "| Swing gauge | x gauge / 5120 (x1 when full)",
    "| Spell | *x3*",
    "| Attack boost | x1.5",
    "| Dead-center close hit | *x2*",
    "| Double damage roll | *x2*",
    "# Spells",
    "- A spell's element level = magic base + the spell's power + its attribute / 6.",
    "- {A11} counts for {E0} and {E1}, {A12} for {E2} and {E3}, {A13} for {E4} and {E5}.",
    "# Hits on You",
    "- For {D0}, {D1} and {D2}, level L against your defense K deals *L x 32500 / (K x (650 - L))*.",
    "- Each element uses magic defense + that element defense as K.",
    "- Each element deals at least 1, except {E2}.",
    "# Wards",
    "|! Ward | Effect",
    "| {E0} | {E0} level / 4",
    "| {E3} | {E3} level / 4",
    "| {E2} | No {E2} damage, no poisoning",
};

const char *const elements[] = {
    "= Every creature takes each damage kind by its own weight. Low weight means more damage.",
    "# Creature Weights",
    "- Damage goes as 1 / weight. *50* is usual.",
    "|! Book Label | Weight",
    "| Weak | 40 or less",
    "| Strong | 63 or more",
    "| Immune | 1000 or more",
    "The creature book's panel lists these for each creature.",
    "# Weapon Elements",
    "- Only a *{E5}* weapon's element counts, and it hits as *{E0}*.",
    "- Its level = magic base + its amount / 2 + a {E5} bracelet's amount / 4.",
    "- Other weapon elements add nothing.",
    "- Gameplay > Bug Fixes > Weapon Elements makes each element count as itself.",
    "# Your Element Defense",
    "- See Combat Stats.",
};

const char *const gear_effects[] = {
    "= Some gear has hidden bonuses. The same bonus on several pieces adds up.",
    "|! Bonus | Effect",
    "| HP regeneration | +1 HP every 100 / bonus ticks, below half HP only",
    "| MP regeneration | +1 MP every 100 / bonus ticks, below half MP only",
    "| Double damage | *5%* chance a hit deals x2, per point",
    "| HP or MP drain | Returns a share of the damage you deal",
    "| Ailment shortening | Shorter ailments (Ailments)",
    "# Regeneration",
    "- HP and MP come back on their own only with regeneration gear.",
    "- The interval rounds down. At a bonus of *50* or more it is every tick, 15 a second.",
    "- More regeneration than 50 adds nothing.",
    "# Where to See Them",
    "- The Special panel lists an item's bonuses and the total of what you wear.",
};

const char *const ailments[] = {
    "= Ailments wear off with time. Resistance stops some; recovery makes the rest shorter.",
    "# Resistance",
    ("- Paralysis, darkness, slow and curse are resisted about *(physical base / 20 + {A13} x 3 / 80 + {E5} defense "
     "x 60 / 255)%* of the time."),
    "- Poison uses {A12} and {E2} defense in place of {A13} and {E5} defense.",
    "# Length",
    "|! Ailment | Length | Effect",
    "| Paralysis | 7.5 s | -",
    "| Slow | 30 s | Halves {A1}",
    "| Darkness | 60 s | -",
    "| Poison | 60 s | -",
    "| Curse | *10 min* | Halves physical and magic base",
    "- Lengths are at recovery 53 with no gear.",
    "- Each recovery point above 53 takes about *0.85%* off.",
    "- Ailment-shortening gear scales the lengths too.",
    "- Neither shortens a curse.",
};

const char *const gauges[] = {
    "= Every swing and every spell waits on a gauge. A full gauge gives full power.",
    "# Weapon Gauge",
    "- A swing's power is its gauge. A full gauge (5120) deals full damage.",
    "- Swinging early deals less.",
    "# Magic Gauge",
    "- Casting needs a full gauge.",
    "- After a cast the gauge waits 0.75 s, then refills in 1.8 s.",
    "- That is about *2.5 s* at any {A8}.",
    "- Gameplay > Bug Fixes > Focus and Speed Gauges lets {A8} shorten it.",
    "# Keys",
    "|! Action | Key",
    "| Attack | {K:right_hand}",
    "| Right hand magic | {K:cast_right}",
    "| Left hand magic | {K:cast_left}",
};

const char *const durability[] = {
    "= Weapons, armor and rings wear down with use. Shops repair them for HP.",
    "# Weapons",
    "|! Your hit takes | Wear",
    "| Under 1/4 of the creature's max HP | 3",
    "| Under 1/2 | 2",
    "| Under all of it | 1",
    "- Every *7* wear costs 1 durability.",
    "# Armor",
    "- A hit of 1/20 of your max HP or more adds (damage x 10 / max HP + 1) x 2 wear.",
    "- Every *5* wear costs 1 durability of a worn piece.",
    "- With the shield raised, the shield takes most of it.",
    "- Acid doubles it, unless an {E3} ward is on.",
    "# Rings",
    "- Each cast costs 1 durability. A ring at 0 casts nothing.",
    "# Repair",
    "- Price = the item's price x 2/3 x the durability missing, paid in HP.",
    "- A broken item (0 durability) costs twice that.",
};

const char *const weight[] = {
    "= Only equipped items count toward the weight limit. Over it, you slow down and lose HP.",
    "# Limit",
    "- Weight limit = *max HP / 12 + 120*.",
    "- Carried items weigh nothing.",
    "- The menus show weights x 100 / 454, or x 1 / 10 with the Japanese disc.",
    "# Over the Limit",
    "- Walk speed drops by the excess / 5, down to standing still.",
    "- You lose weight / 10 - limit / 10 HP *once a second*. This can kill you.",
};

const char *const soul_pods[] = {
    "= Soul Pods and kills raise your attributes for good.",
    "# Soul Pods",
    "- A Soul Pod gives points to place.",
    "- Each point applies at once and *cannot be undone*.",
    "- A point raises max HP or MP by 1, or by 5 for {A0} and {A7}.",
    "- It also raises what that attribute raises (Attributes).",
    "# Kill Bonuses",
    "- Killing a creature adds its kill bonuses to your attributes at once.",
    "- The creature book's second page lists them.",
};

#define TOPIC(id, title, lines) {id, title, lines, int(sizeof(lines) / sizeof((lines)[0]))}
const Topic topics[] = {
    TOPIC("panels", "Item Stats", stats_panels),
    TOPIC("attributes", "Attributes", attributes),
    TOPIC("combat", "Combat Stats", combat_stats),
    TOPIC("damage", "Damage", damage),
    TOPIC("elements", "Elements", elements),
    TOPIC("gear", "Gear Effects", gear_effects),
    TOPIC("ailments", "Ailments", ailments),
    TOPIC("gauges", "Gauges", gauges),
    TOPIC("durability", "Durability", durability),
    TOPIC("weight", "Weight", weight),
    TOPIC("soulpods", "Soul Pods", soul_pods),
};
#undef TOPIC
constexpr int topic_total = int(sizeof(topics) / sizeof(topics[0]));

// the actions a {K:id} names (controls.h's ids)
const struct {
    const char *id;
    int action;
} key_actions[] = {
    {"right_hand", PORT_ACT_RIGHT_HAND}, {"left_hand", PORT_ACT_LEFT_HAND}, {"cast_right", PORT_ACT_CAST_RIGHT},
    {"cast_left", PORT_ACT_CAST_LEFT},   {"stats", PORT_ACT_STATS},          {"map", PORT_ACT_MAP},
};

int action_of(const std::string &id) {
    for (const auto &k : key_actions) {
        if (id == k.id) {
            return k.action;
        }
    }
    return -1;
}

const char *action_id(int action) {
    for (const auto &k : key_actions) {
        if (k.action == action) {
            return k.id;
        }
    }
    return "?";
}

// ---- The names ----------------------------------------------------------------------------------------------------
const char *fallback_attribute(int i) {
    static const char *const names[14] = {"STR", "SPD", "DEF", "BAL", "SLA", "SMH", "PIR",
                                          "SPR", "FOC", "HAM", "PUR", "PAR", "MEL", "SOL"};
    return names[i];
}
const char *fallback_element(int i) {
    static const char *const names[6] = {"Fire", "Cold", "Poison", "Acid", "Holy", "Dark"};
    return names[i];
}
const char *fallback_damage_kind(int i) {
    static const char *const names[3] = {"Slash", "Smash", "Pierce"};
    return names[i];
}

GuideNames names_now = {fallback_attribute, fallback_element, fallback_damage_kind};

// the disc's FIRE, SLASH in the reading text's case: Fire, Slash (the attributes' short forms stay as they are)
std::string title_case(const char *name) {
    std::string out;
    bool first = true;
    for (const char *p = name; *p != 0; p++) {
        char c = *p;
        if (c >= 'A' && c <= 'Z' && !first) {
            c = char(c - 'A' + 'a');
        }
        first = c == ' ' || c == '-';
        out += c;
    }
    return out;
}

// {A0}..{A13}, {E0}..{E5}, {D0}..{D2} put in; {K:..} and marks left; `bad` gets what is not a name
// a topic's words as written, or in the menus' language (docs/F1_MENU.md, "Languages")
using Words = std::string (*)(std::string_view);

std::string as_written(std::string_view english) {
    return std::string(english);
}

std::string expand(const char *text, Words words, std::string *bad) {
    std::string out;
    for (const char *p = text; *p != 0; p++) {
        int n = 0, len = 0;
        if (p[0] == '{' && (p[1] == 'A' || p[1] == 'E' || p[1] == 'D') && std::sscanf(p + 2, "%d}%n", &n, &len) == 1 &&
            len > 0) {
            int limit = p[1] == 'A' ? 14 : p[1] == 'E' ? 6 : 3;
            if (n < 0 || n >= limit) {
                if (bad != nullptr) {
                    *bad += std::string(p, size_t(2 + len)) + " ";
                }
                n = 0;
            }
            out += p[1] == 'A' ? std::string(names_now.attribute(n))
                   : p[1] == 'E' ? words(title_case(names_now.element(n)))
                                 : words(title_case(names_now.damage_kind(n)));
            p += 1 + len;
            continue;
        }
        out += *p;
    }
    return out;
}

std::string trimmed(const std::string &s) {
    size_t from = s.find_first_not_of(' '), to = s.find_last_not_of(' ');
    return from == std::string::npos ? std::string() : s.substr(from, to - from + 1);
}

std::vector<std::string> cells_of(const std::string &row) {
    std::vector<std::string> cells;
    size_t from = 0;
    while (true) {
        size_t bar = row.find('|', from);
        cells.push_back(trimmed(row.substr(from, bar == std::string::npos ? std::string::npos : bar - from)));
        if (bar == std::string::npos) {
            return cells;
        }
        from = bar + 1;
    }
}

std::vector<GuideBlock> blocks_of(const Topic &t, Words words, std::string *bad) {
    std::vector<GuideBlock> out;
    for (int i = 0; i < t.count; i++) {
        std::string line = expand(words(t.lines[i]).c_str(), words, bad);
        if (line.rfind("|", 0) == 0) {
            bool header = line.rfind("|!", 0) == 0;
            std::vector<std::string> cells = cells_of(line.substr(header ? 2 : 1));
            if (header || out.empty() || out.back().kind != GuideBlockKind::table) {
                GuideBlock table{GuideBlockKind::table, "", {}, header};
                out.push_back(table);
            }
            out.back().rows.push_back(cells);
            continue;
        }
        GuideBlockKind kind = GuideBlockKind::text;
        size_t skip = 0;
        if (line.rfind("= ", 0) == 0) {
            kind = GuideBlockKind::summary;
            skip = 2;
        } else if (line.rfind("# ", 0) == 0) {
            kind = GuideBlockKind::heading;
            skip = 2;
        } else if (line.rfind("- ", 0) == 0) {
            kind = GuideBlockKind::bullet;
            skip = 2;
        }
        out.push_back(GuideBlock{kind, line.substr(skip), {}, false});
    }
    return out;
}

// ---- RML ----------------------------------------------------------------------------------------------------------
void escape_into(std::string &out, char c) {
    switch (c) {
    case '&':
        out += "&amp;";
        break;
    case '<':
        out += "&lt;";
        break;
    case '>':
        out += "&gt;";
        break;
    case '"':
        out += "&quot;";
        break;
    default:
        out += c;
    }
}

// a line's words as RML: marks as <em>, keys as their pictures, a lone x or one before a number ("x2") as the times
// sign
std::string inline_rml(const std::string &text, GuideKeyRml key) {
    std::string out;
    bool em = false;
    for (size_t i = 0; i < text.size(); i++) {
        char c = text[i];
        if (c == '*') {
            out += em ? "</em>" : "<em>";
            em = !em;
        } else if (c == '{' && text.compare(i, 3, "{K:") == 0 && text.find('}', i) != std::string::npos) {
            size_t end = text.find('}', i);
            int action = action_of(text.substr(i + 3, end - i - 3));
            std::string picture = action >= 0 && key != nullptr ? key(action) : std::string();
            out += picture.empty() ? std::string("<unbound>-</unbound>") : picture;
            i = end;
        } else if (c == 'x' && (i == 0 || text[i - 1] == ' ' || text[i - 1] == '(') &&
                   (i + 1 == text.size() || text[i + 1] == ' ' || (text[i + 1] >= '0' && text[i + 1] <= '9'))) {
            out += "\xC3\x97"; // (U+00D7, a multiplication sign: Cabin has it)
        } else {
            escape_into(out, c);
        }
    }
    if (em) {
        out += "</em>";
    }
    return out;
}

} // namespace

void guide_set_names(const GuideNames &names) {
    names_now.attribute = names.attribute != nullptr ? names.attribute : fallback_attribute;
    names_now.element = names.element != nullptr ? names.element : fallback_element;
    names_now.damage_kind = names.damage_kind != nullptr ? names.damage_kind : fallback_damage_kind;
}

int guide_topic_count() {
    return topic_total;
}

const char *guide_topic_title(int topic) {
    return topic >= 0 && topic < topic_total ? topics[topic].title : "";
}

const char *guide_topic_id(int topic) {
    return topic >= 0 && topic < topic_total ? topics[topic].id : "";
}

int guide_topic_of(const char *id) {
    for (int i = 0; i < topic_total; i++) {
        if (std::strcmp(topics[i].id, id) == 0) {
            return i;
        }
    }
    return -1;
}

std::vector<GuideBlock> guide_blocks(int topic) {
    if (topic < 0 || topic >= topic_total) {
        return {};
    }
    return blocks_of(topics[topic], as_written, nullptr);
}

std::vector<std::string> guide_lines(int topic) {
    if (topic < 0 || topic >= topic_total) {
        return {};
    }
    return {topics[topic].lines, topics[topic].lines + topics[topic].count};
}

std::string guide_topic_rml(int topic, GuideKeyRml key) {
    std::string out;
    if (topic < 0 || topic >= topic_total) {
        return out;
    }
    out += "<gtitle>";
    for (char c : ui_text::shown(topics[topic].title)) {
        escape_into(out, c);
    }
    out += "</gtitle>";
    for (const GuideBlock &b : blocks_of(topics[topic], ui_text::shown, nullptr)) {
        switch (b.kind) {
        case GuideBlockKind::summary:
            out += "<gsum>" + inline_rml(b.text, key) + "</gsum>";
            break;
        case GuideBlockKind::heading:
            out += "<gh>" + inline_rml(b.text, key) + "</gh>";
            break;
        case GuideBlockKind::text:
            out += "<gp>" + inline_rml(b.text, key) + "</gp>";
            break;
        case GuideBlockKind::bullet:
            out += "<gli><dot/>" + inline_rml(b.text, key) + "</gli>";
            break;
        case GuideBlockKind::table: {
            // (two columns: the first a label; three: a label and two values. The first column as wide as it needs,
            // the rest share what is left)
            size_t columns = b.rows.empty() ? 0 : b.rows[0].size();
            out += std::string("<table class=\"gt c") + std::to_string(columns) + "\">";
            for (size_t r = 0; r < b.rows.size(); r++) {
                bool head = b.header && r == 0;
                out += head ? "<tr class=\"head\">" : "<tr>";
                for (size_t c = 0; c < b.rows[r].size(); c++) {
                    out += c == 0 ? std::string("<td class=\"first\">") : "<td class=\"col" + std::to_string(c) + "\">";
                    out += inline_rml(b.rows[r][c], key);
                    out += "</td>";
                }
                out += "</tr>";
            }
            out += "</table>";
            break;
        }
        }
    }
    return out;
}

std::string guide_plain(const std::string &text, GuideBinding binding) {
    std::string out;
    for (size_t i = 0; i < text.size(); i++) {
        char c = text[i];
        if (c == '*') {
            continue;
        }
        if (c == '{' && text.compare(i, 3, "{K:") == 0 && text.find('}', i) != std::string::npos) {
            size_t end = text.find('}', i);
            int action = action_of(text.substr(i + 3, end - i - 3));
            const char *name = action >= 0 && binding != nullptr ? binding(action) : nullptr;
            out += "[" + std::string(name != nullptr && name[0] != 0 ? name : action_id(action)) + "]";
            i = end;
            continue;
        }
        out += c;
    }
    return out;
}

std::string guide_check() {
    std::string problems;
    auto problem = [&](const Topic &t, const std::string &what) { problems += std::string(t.id) + ": " + what + "\n"; };
    for (const Topic &t : topics) {
        std::string bad;
        std::vector<GuideBlock> blocks = blocks_of(t, ui_text::shown, &bad);
        if (!bad.empty()) {
            problem(t, "unknown names " + bad);
        }
        if (blocks.empty() || blocks[0].kind != GuideBlockKind::summary) {
            problem(t, "does not start with its summary");
        }
        for (size_t i = 0; i < blocks.size(); i++) {
            const GuideBlock &b = blocks[i];
            if (i > 0 && b.kind == GuideBlockKind::summary) {
                problem(t, "a second summary");
            }
            if (b.kind == GuideBlockKind::heading && (i + 1 == blocks.size() || blocks[i + 1].kind ==
                                                                                   GuideBlockKind::heading)) {
                problem(t, "heading " + b.text + " has nothing under it");
            }
            std::vector<std::string> texts;
            if (b.kind == GuideBlockKind::table) {
                if (b.rows.size() < 2) {
                    problem(t, "a table of one row");
                }
                for (const auto &row : b.rows) {
                    if (row.size() != b.rows[0].size()) {
                        problem(t, "a table's rows differ in length (" + row[0] + ")");
                    }
                    for (const std::string &cell : row) {
                        texts.push_back(cell);
                    }
                }
            } else {
                texts.push_back(b.text);
            }
            for (const std::string &text : texts) {
                size_t stars = 0;
                for (char c : text) {
                    stars += c == '*';
                }
                if (stars % 2 != 0) {
                    problem(t, "a mark left open: " + text);
                }
                for (size_t k = text.find("{K:"); k != std::string::npos; k = text.find("{K:", k + 1)) {
                    size_t end = text.find('}', k);
                    if (end == std::string::npos || action_of(text.substr(k + 3, end - k - 3)) < 0) {
                        problem(t, "an unknown key: " + text);
                    }
                }
                if (text.find('{') != std::string::npos && text.find("{K:") == std::string::npos) {
                    problem(t, "a name not put in: " + text);
                }
                // (the copy rules: no colon-then-list in running text)
                if (b.kind != GuideBlockKind::table && text.find(": ") != std::string::npos) {
                    problem(t, "a colon in running text: " + text);
                }
            }
        }
    }
    return problems;
}
