/*
 * Merged Equipment (settings key merged_equipment, docs/GAMEPLAY.md): EQUIP and EQUIP INFO are one screen, EQUIP INFO's,
 * with a page of its own: every slot by name beside the figure, and while an item is chosen, the list of what fits with
 * what each would change.
 *
 * Here is the page's plan: its rows, which slot each is and how the cursor walks them (port/menu/merged_equip.c: no
 * state, no game headers). The screen is game/st_merged_equip.c. Safe to include from game code.
 *
 * A `cursor` is the equip info's own (MenuScratch.cursor, 0 to 21): a place on its figure. The armour and the gloves have
 * two each.
 */
#ifndef PORT_MERGED_EQUIP_H
#define PORT_MERGED_EQUIP_H

#ifdef __cplusplus
extern "C" {
#endif

#define PORT_GEAR_ROWS 20
#define PORT_GEAR_CURSORS 22

/* the row that lists the slot under `cursor` */
int port_gear_row(int cursor);
/* where the cursor goes for `row`: it stays when it is on that row already */
int port_gear_cursor(int row, int cursor);
/* the cursor `by` rows down (up: less than 0), round the ends */
int port_gear_step(int cursor, int by);
/* the slot's index in the game's equipment (EQUIP_SLOT_*) */
int port_gear_slot(int cursor);
/* what the page calls the slot, in capitals: 6 letters at most, or in full for a page with the room (14) */
const char *port_gear_label(int cursor);
const char *port_gear_full_label(int cursor);

/* the first of `shown` rows to draw of a list of `count`, so that row `at` is among them, in the middle when it can be */
int port_gear_first_shown(int count, int at, int shown);

/* `text` in the glyph codes of the 640-wide screens' font (STAT.T member 1), ended by 0xffff, cut to `room` codes with
 * the end; capitals and digits, anything else is a space */
void port_menu_wide_font_codes(const char *text, unsigned short *codes, int room);

/* render_settings.merged_equipment (port/render/render.c) */
int port_merged_equipment_enabled(void);

#ifdef __cplusplus
}
#endif

#endif
