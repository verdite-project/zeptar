/*
 * The status row's layout (docs/AUTOMAP.md "The minimap and the status icons"), for what draws it
 * (port/render/render_status_row.c) and what keeps clear of it (port/automap/status_hud.c). */
#ifndef PORT_STATUS_ROW_H
#define PORT_STATUS_ROW_H

/* the status row: a cell an icon, all the same size, from under the left end of the HP gauge (records 0, 2: x 13 .. 125,
 * y 32 .. 37) to the right, a second line under the first once one is as long as the gauge. In logical pixels; on the
 * screen the cells are the nearest that holds whole pixels (render_status_row.c) */
#define PORT_STATUS_ROW_X 13
#define PORT_STATUS_ROW_Y 38
#define PORT_STATUS_ROW_CELL 16
#define PORT_STATUS_ROW_GAP 2
#define PORT_STATUS_ROW_LENGTH 6

/* the row's lower edge with `count` icons (1 or more) in it */
static inline int port_status_row_bottom(int count) {
    return PORT_STATUS_ROW_Y + (count - 1) / PORT_STATUS_ROW_LENGTH * (PORT_STATUS_ROW_CELL + PORT_STATUS_ROW_GAP) +
           PORT_STATUS_ROW_CELL;
}

#endif
