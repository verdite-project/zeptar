/* Merged Equipment's page: every place of the figure in a row, the moves, the list's window and the font's codes */
#include <stdio.h>
#include <string.h>

#include <port/merged_equip.h>

static int failures;

#define CHECK(ok, ...)                                                                                                 \
    do {                                                                                                               \
        if (!(ok)) {                                                                                                   \
            printf("FAIL line %d: ", __LINE__);                                                                        \
            printf(__VA_ARGS__);                                                                                       \
            printf("\n");                                                                                              \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static void test_rows(void) {
    /* the game's slots (EQUIP_SLOT_*) of the rows */
    static const int slots[PORT_GEAR_ROWS] = { 3, 4, 16, 17, 8, 9, 2, 10, 1, 14, 7, 0, 6, 13, 12, 5, 19, 11, 20, 18 };
    int row, cursor;

    for (row = 0; row < PORT_GEAR_ROWS; row++) {
        cursor = port_gear_cursor(row, row == 0 ? 8 : 3); /* (from another row) */
        CHECK(port_gear_row(cursor) == row, "row %d's cursor %d is in row %d", row, cursor, port_gear_row(cursor));
        CHECK(port_gear_slot(cursor) == slots[row], "row %d is slot %d", row, port_gear_slot(cursor));
    }
    for (cursor = 0; cursor < PORT_GEAR_CURSORS; cursor++) {
        row = port_gear_row(cursor);
        CHECK(port_gear_cursor(row, cursor) == cursor, "cursor %d leaves its own row", cursor);
        CHECK(port_gear_slot(cursor) == slots[row], "cursor %d in row %d", cursor, row);
        CHECK(strlen(port_gear_label(cursor)) <= 6, "\"%s\"", port_gear_label(cursor));
        CHECK(strlen(port_gear_full_label(cursor)) <= 14, "\"%s\"", port_gear_full_label(cursor));
    }
}

static void test_steps(void) {
    int cursor;

    for (cursor = 0; cursor < PORT_GEAR_CURSORS; cursor++) {
        const int row = port_gear_row(cursor), down = port_gear_step(cursor, 1);

        CHECK(port_gear_row(down) == (row + 1) % PORT_GEAR_ROWS, "down from %d", cursor);
        CHECK(port_gear_row(port_gear_step(down, -1)) == row, "down and up from %d", cursor);
    }
    CHECK(port_gear_step(3, -1) == 19, "up from the right hand: the last quick item");
    CHECK(port_gear_step(19, 1) == 3, "down from the last quick item: the right hand");
}

static void test_window(void) {
    int count, at;

    for (count = 1; count < 40; count++) {
        for (at = 0; at < count; at++) {
            const int first = port_gear_first_shown(count, at, 7);

            CHECK(first >= 0 && first <= at && at < first + 7, "row %d of %d from %d", at, count, first);
            CHECK(count <= 7 ? first == 0 : first + 7 <= count, "%d of %d leaves rows empty", first, count);
        }
    }
}

static void test_codes(void) {
    const unsigned short want[] = { 40, 49, 30, 5, 0xffff }; /* R, a space, H, 1 */
    unsigned short codes[8];

    port_menu_wide_font_codes("R H1", codes, 8);
    CHECK(memcmp(codes, want, sizeof want) == 0, "the codes of R H1");
    memset(codes, 0x55, sizeof codes);
    port_menu_wide_font_codes("HELM", codes, 3);
    CHECK(codes[1] == 27 && codes[2] == 0xffff && codes[3] == 0x5555, "cut to its room");
    port_menu_wide_font_codes("HELM", codes, 1);
    CHECK(codes[0] == 0xffff, "room for the end alone");
}

int main(void) {
    test_rows();
    test_steps();
    test_window();
    test_codes();
    printf("merged equipment: %s\n", failures == 0 ? "ok" : "FAILED");
    return failures != 0;
}
