/* The merged equipment page's plan (port/include/port/merged_equip.h) */
#include <port/merged_equip.h>

#define NAMES_END 0xffff
#define SPACE 49

#define LOWER_ARMOR 10 /* the figure's legs, a second place for the armour */
#define LEFT_GLOVE 16

/* the hands first, what is changed most; then the armour from the head down, the jewels, the quick items */
static const struct {
    signed char cursor;
    const char *label;
    const char *full;
} rows[PORT_GEAR_ROWS] = {
    { 3, "R HAND", "RIGHT HAND" }, { 4, "R RESR", "RIGHT RESERVE" },
    { 17, "L HAND", "LEFT HAND" }, { 18, "L RESR", "LEFT RESERVE" },
    { 8, "HELMET", "HELMET" }, { 9, "ARMOR", "ARMOR" }, { 2, "GLOVES", "GLOVES" }, { 11, "BOOTS", "BOOTS" },
    { 1, "R BRAC", "RIGHT BRACELET" }, { 15, "L BRAC", "LEFT BRACELET" }, { 7, "AMULET", "AMULET" },
    { 0, "R RING", "RIGHT RING" }, { 6, "R MAG", "RIGHT MAGIC" }, { 14, "L RING", "LEFT RING" }, { 13, "L MAG", "LEFT MAGIC" },
    { 5, "QUICK1", "QUICK ITEM 1" }, { 20, "QUICK2", "QUICK ITEM 2" }, { 12, "QUICK3", "QUICK ITEM 3" },
    { 21, "QUICK4", "QUICK ITEM 4" }, { 19, "QUICK5", "QUICK ITEM 5" },
};

int port_gear_row(int cursor) {
    int row;

    if (cursor == LOWER_ARMOR) {
        cursor = 9;
    } else if (cursor == LEFT_GLOVE) {
        cursor = 2;
    }
    for (row = 0; row < PORT_GEAR_ROWS; row++) {
        if (rows[row].cursor == cursor) {
            return row;
        }
    }
    return 0;
}

int port_gear_cursor(int row, int cursor) {
    return port_gear_row(cursor) == row ? cursor : rows[row].cursor;
}

int port_gear_step(int cursor, int by) {
    const int row = (port_gear_row(cursor) + by) % PORT_GEAR_ROWS;

    return port_gear_cursor(row < 0 ? row + PORT_GEAR_ROWS : row, cursor);
}

int port_gear_slot(int cursor) {
    if (cursor == LEFT_GLOVE) {
        return 2;
    }
    return cursor < LOWER_ARMOR ? cursor : cursor - 1; /* (menu_equip_info_run's) */
}

const char *port_gear_label(int cursor) {
    return rows[port_gear_row(cursor)].label;
}

const char *port_gear_full_label(int cursor) {
    return rows[port_gear_row(cursor)].full;
}

int port_gear_first_shown(int count, int at, int shown) {
    int first = at - shown / 2;

    if (first > count - shown) {
        first = count - shown;
    }
    return first > 0 ? first : 0;
}

/* (the runs of port/mods/message_table.cpp's kHighRuns that the page needs) */
static unsigned short glyph_code(char c) {
    if (c >= '0' && c <= '9') {
        return (unsigned short)(4 + (c - '0'));
    }
    return c >= 'A' && c <= 'Z' ? (unsigned short)(23 + (c - 'A')) : SPACE;
}

void port_menu_wide_font_codes(const char *text, unsigned short *codes, int room) {
    int i;

    if (room <= 0) {
        return;
    }
    for (i = 0; text[i] != 0 && i + 1 < room; i++) {
        codes[i] = glyph_code(text[i]);
    }
    codes[i] = NAMES_END;
}
