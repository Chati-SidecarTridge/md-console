/**
 * File: console_content.h
 * Description: md-console's content on the card, in the layout
 *              tools/make_sample.py writes (its docstring has the formats):
 *              an index per letter, pictures and tiles per game. Read with
 *              fixed offsets: no index is kept in RAM, one record or one
 *              picture is read when it is needed.
 */
#ifndef CONSOLE_CONTENT_H
#define CONSOLE_CONTENT_H

#include <stdbool.h>
#include <stdint.h>

/* An index record's flags. */
#define CONSOLE_WORKS_ST 0x01u
#define CONSOLE_WORKS_STE 0x02u
#define CONSOLE_PATCHED 0x04u
#define CONSOLE_HAS_TITLE 0x08u
#define CONSOLE_HAS_PLAY 0x10u
#define CONSOLE_HAS_MENU 0x20u

/* A picture: 320x200 at 4 bits a pixel, the left pixel in the high nibble. */
#define CONSOLE_PIC_W 320
#define CONSOLE_PIC_H 200
#define CONSOLE_PIC_ROW_BYTES (CONSOLE_PIC_W / 2)
/* A tile: 64x40, its colours then its ghost's brightness, 4 bits each. */
#define CONSOLE_TILE_W 64
#define CONSOLE_TILE_H 40
#define CONSOLE_TILE_BYTES (CONSOLE_TILE_W * CONSOLE_TILE_H / 2)

typedef struct {
  uint32_t id;
  char title[41];
  char publisher[25];
  char disk[21];
  uint16_t year;
  uint8_t disks;
  uint8_t flags;
  uint32_t menu_id;
} console_game_t;

/* The folder the content lives in (the app's folder, ACONFIG_PARAM_FOLDER). */
void console_content_init(const char *folder);

/* How many games a letter's index holds ('0' for numbers and symbols,
 * 'A'..'Z'); -1 when the index is not on the card. */
int console_index_count(char letter);

/* A letter's game ids and flags, in its index's order, in one pass through
 * the file: at most `max`. Returns how many, or -1 when the index is not on
 * the card. */
int console_index_load(char letter, uint32_t *ids, uint8_t *flags, int max);

/* The k-th record of a letter's index. */
bool console_index_record(char letter, unsigned k, console_game_t *out);

/* Rows [first_row, first_row + rows) of a game's picture, packed (160 bytes
 * a row), and its 16 palette words. `kind` is "PIC" (the title screen) or
 * "PLY" (a play screen) under GAME/, "MNU" (a crackers' menu, `id` the
 * menu's) under MENU/. */
bool console_picture_load(uint32_t id, const char *kind, unsigned first_row,
                          unsigned rows, uint8_t *packed,
                          uint16_t palette[16]);

/* A game's tile: its colours and its ghost's brightness, packed. */
bool console_tile_load(uint32_t id, uint8_t colours[CONSOLE_TILE_BYTES],
                       uint8_t ghost[CONSOLE_TILE_BYTES]);

#endif /* CONSOLE_CONTENT_H */
