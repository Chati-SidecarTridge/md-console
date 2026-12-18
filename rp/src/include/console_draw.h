/**
 * File: console_draw.h
 * Description: md-console's drawing into the chunky buffer, beyond the
 *              template's fb_* and font_*: 4-bit picture rows, titles at
 *              twice the font's size, the checkerboard dither, ghost and
 *              waiting tiles, and a picture's ground and quiet colours.
 */
#ifndef CONSOLE_DRAW_H
#define CONSOLE_DRAW_H

#include <stdbool.h>
#include <stdint.h>

/* `rows` packed picture rows (160 bytes each) to screen rows from y. */
void console_draw_picture_rows(const uint8_t *packed, int rows, int y);

/* Text in font8x8 at x, y: scale 1 or 2 (each pixel 2x2); `outline` >= 0
 * draws the 8 neighbours of every pixel in that colour first. Clipped to
 * the screen. Returns the x after the text. */
int console_draw_text(const char *s, int x, int y, int scale, uint8_t colour,
                      int outline);

/* Every other pixel of a rectangle in a colour: the checkerboard dither, the
 * ST's only transparency. */
void console_draw_dither(int x, int y, int w, int h, uint8_t colour);

/* A 64x40 tile at x, y, clipped to the screen. In colour: its own palette
 * indices (the screen's palette must be the tile's picture's). As a ghost:
 * an ordered dither of its brightness between `ground` and `quiet`. */
void console_draw_tile(const uint8_t *colours, const uint8_t *ghost, int x,
                       int y, bool in_colour, uint8_t ground, uint8_t quiet);

/* A tile not there yet: its outline in `quiet`, the inside dotted. */
void console_draw_tile_waiting(int x, int y, uint8_t ground, uint8_t quiet);

/* A 1-pixel frame around a w x h box at x, y, one pixel outside it. */
void console_draw_frame(int x, int y, int w, int h, uint8_t colour);

/* A picture's ground (its darkest colour, the padding entries ignored) and
 * quiet colour (the closest to mid-brightness) from its 16 ST palette words;
 * index 15 is white and never chosen. */
void console_palette_roles(const uint16_t palette[16], uint8_t *ground,
                           uint8_t *quiet);

#endif /* CONSOLE_DRAW_H */
