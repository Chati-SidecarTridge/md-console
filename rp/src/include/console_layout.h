/**
 * File: console_layout.h
 * Description: Where things go on md-console's browsing screen: the row's
 *              scroll and the tiles it shows, the easing of a scroll, the
 *              position bar's marker and the letter rail's places. Plain C,
 *              no SDK: tests/host/test_console_layout.c.
 */
#ifndef CONSOLE_LAYOUT_H
#define CONSOLE_LAYOUT_H

#define CONSOLE_ROW_X 8      /* the first tile's left edge */
#define CONSOLE_TILE_PITCH 72 /* a 64-pixel tile and 8 between */
#define CONSOLE_RAIL_PITCH 11 /* one rail letter every 11 pixels */
#define CONSOLE_LETTERS 27    /* '0' (numbers and symbols), then A..Z */

/* The row's scroll, in pixels, that puts the focus at the second place (the
 * first while the focus is the first game). */
int console_row_scroll(int focus);

/* The games the row shows at a scroll of `scroll` pixels on a screen
 * `screen_w` wide: [*first, *last], clipped to [0, count). Returns how many. */
int console_row_visible(int scroll, int count, int screen_w, int *first,
                        int *last);

/* One frame of an eased scroll from `now` towards `target`: a third of the
 * way, at least a pixel. */
int console_ease(int now, int target);

/* The position bar's marker for `focus` of `count` in a bar `bar_w` wide:
 * its left edge (from the bar's) and width (a window of 4 games, at least 3
 * pixels). */
void console_bar_marker(int focus, int count, int bar_w, int *x, int *w);

/* The rail's letter for position i (0..26) and its x on a screen `screen_w`
 * wide, the rail centred. */
char console_rail_letter(int i);
int console_rail_x(int i, int screen_w);

#endif /* CONSOLE_LAYOUT_H */
