/* The title's PRESS START takes CROSS too, and its VS MODE only shows a message (game/st_title.c): pad 1's held
 * buttons as TITLE.EXE is given them; unchanged in every other program */
#ifndef PORT_TITLE_H
#define PORT_TITLE_H

unsigned int st_title_buttons(unsigned int held);

#endif
