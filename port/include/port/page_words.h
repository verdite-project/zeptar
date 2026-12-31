/*
 * Words on a page of the game's that the port draws (docs/ON_SCREEN.md): in the 320-wide pages' font, one art pixel to one of
 * the screen's 240 rows, whatever the page's own columns are. The game's 640-wide pages have a font of thin strokes that
 * lose every other column in a picture of 240 lines.
 *
 * The page writes them as it draws a frame, between begin and end; they are shown with that frame (port/ui/page_words_view.h),
 * which render_rec_page_words marks. x and y are the 320 x 240 screen's; a widescreen picture has columns to either side.
 * port/menu/page_words.c. Safe to include from game code. Main thread.
 */
#ifndef PORT_PAGE_WORDS_H
#define PORT_PAGE_WORDS_H

#ifdef __cplusplus
extern "C" {
#endif

#define PORT_PAGE_WORDS_MOST 128 /* on one frame; more are left out */
#define PORT_PAGE_WORDS_ROOM 96  /* bytes of one (UTF-8), with its end; a longer one is cut */

typedef enum { PORT_INK_TEXT, PORT_INK_DIM, PORT_INK_TITLE, PORT_INK_GOOD, PORT_INK_BAD } PortInk;

typedef enum {
    PORT_WORDS_WHOLE,   /* from x on */
    PORT_WORDS_RIGHT,   /* ending at x */
    PORT_WORDS_CUT,     /* from x on, cut short to `width` */
    PORT_WORDS_PASSING  /* the same, but what is too long passes by (the row under the cursor) */
} PortWordsPlace;

typedef struct {
    short x, y, width;
    unsigned char place; /* PortWordsPlace */
    unsigned char ink;   /* PortInk */
    char text[PORT_PAGE_WORDS_ROOM];
} PortPageWords;

/* a frame's words begin; the last frame's stay shown until the end */
void port_page_words_begin(void);
void port_page_words(int x, int y, PortInk ink, const char *text);
void port_page_words_right(int right, int y, PortInk ink, const char *text);
void port_page_words_cut(int x, int y, int width, PortInk ink, const char *text);
void port_page_words_passing(int x, int y, int width, PortInk ink, const char *text);
/* the frame is drawn: its words are the ones shown */
void port_page_words_end(void);
/* the ones shown, `count` of them */
const PortPageWords *port_page_words_shown(int *count);

#ifdef __cplusplus
}
#endif

#endif
