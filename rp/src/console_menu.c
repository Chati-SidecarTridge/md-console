/**
 * File: console_menu.c
 * Description: md-console's menu (console_menu.h): the focused game's title
 *              screen as the hero, its palette the screen's, and a row of
 *              its letter's tiles, the focused one in colour, the others as
 *              ghosts in its colours. The controls are read once a frame and
 *              logged.
 */
#include "console_menu.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "console_content.h"
#include "console_draw.h"
#include "console_input.h"
#include "debug.h"
#include "fb.h"
#include "fb_blit.h"
#include "fb_chunked.h"
#include "ikbd.h"
#include "palette.h"
#include "pico/time.h"

#define W FB_CHUNKED_W

/* The hero: the title screen's rows 30..149 on screen rows 0..119. */
#define HERO_FIRST_ROW 30
#define HERO_ROWS 120
#define HERO_TEXT_Y 104 /* the title's baseline band and the facts below it */
#define HERO_FACTS_Y 108
/* The row of tiles: 64x40, 8 pixels apart, the focus at the second place. */
#define ROW_Y 150
#define TILE_PITCH 72
#define ROW_X 8
#define TILES_SHOWN 5
#define TITLE_2X_CHARS 19 /* 2x fits 19 characters across the screen */

#define MAX_LETTER_GAMES 320 /* S, the largest letter, holds 295 */
#define TILE_CACHE 6 /* the 5 tiles on screen and one more */

typedef struct {
  uint32_t id;
  bool loaded;
  bool missing;
  uint32_t used;
  uint8_t colours[CONSOLE_TILE_BYTES];
  uint8_t ghost[CONSOLE_TILE_BYTES];
} tile_slot_t;

static console_input_t s_input;
static char s_letter = 'T';
static int s_count;
static uint32_t s_ids[MAX_LETTER_GAMES];
static uint8_t s_flags[MAX_LETTER_GAMES];
static int s_focus;
static uint32_t s_fires;

static console_game_t s_shown; /* the game in the hero */
static bool s_has_shown;
static uint8_t s_hero[HERO_ROWS * CONSOLE_PIC_ROW_BYTES];
static bool s_hero_picture;
static uint16_t s_palette[16];
static uint8_t s_ground = 15, s_quiet = 0;

static tile_slot_t s_tiles[TILE_CACHE];
static uint32_t s_tick;

static const char *const k_names[] = {"UP", "DOWN", "LEFT", "RIGHT", "FIRE"};
/* Until a picture brings its own: greys, white at 15. */
static const uint16_t k_grey[16] = {0x000, 0x111, 0x222, 0x333, 0x444, 0x555,
                                    0x666, 0x222, 0x333, 0x444, 0x555, 0x666,
                                    0x111, 0x222, 0x333, 0x777};

static uint32_t now_ms(void) { return to_ms_since_boot(get_absolute_time()); }

/* The letter's game ids and flags, read once, record by record. */
static void load_letter(char letter) {
  s_letter = letter;
  s_count = console_index_count(letter);
  if (s_count < 0) s_count = 0;
  if (s_count > MAX_LETTER_GAMES) s_count = MAX_LETTER_GAMES;
  for (int k = 0; k < s_count; k++) {
    console_game_t g;
    if (!console_index_record(letter, (unsigned)k, &g)) {
      s_count = k;
      break;
    }
    s_ids[k] = g.id;
    s_flags[k] = g.flags;
  }
  s_focus = 0;
  DPRINTF("menu: letter %c, %d games\n", letter, s_count);
}

static void show_game(int k) {
  if (k < 0 || k >= s_count) return;
  if (s_has_shown && s_shown.id == s_ids[k]) return;
  if (!console_index_record(s_letter, (unsigned)k, &s_shown)) return;
  s_has_shown = true;
  s_hero_picture = (s_shown.flags & CONSOLE_HAS_TITLE) &&
                   console_picture_load(s_shown.id, "PIC", HERO_FIRST_ROW,
                                        HERO_ROWS, s_hero, s_palette);
  if (!s_hero_picture) memcpy(s_palette, k_grey, sizeof s_palette);
  s_palette[15] = 0x777;
  palette_set(s_palette);
  console_palette_roles(s_palette, &s_ground, &s_quiet);
  DPRINTF("menu: hero %s (%08lX)%s\n", s_shown.title, (unsigned long)s_shown.id,
          s_hero_picture ? "" : ", no picture");
}

static tile_slot_t *tile_for(int k) {
  uint32_t id = s_ids[k];
  tile_slot_t *slot = NULL, *oldest = &s_tiles[0];
  for (int i = 0; i < TILE_CACHE; i++) {
    if (s_tiles[i].loaded && s_tiles[i].id == id) slot = &s_tiles[i];
    if (s_tiles[i].used < oldest->used) oldest = &s_tiles[i];
  }
  if (!slot) {
    slot = oldest;
    slot->id = id;
    slot->loaded = true;
    slot->missing = !(s_flags[k] & CONSOLE_HAS_TITLE) ||
                    !console_tile_load(id, slot->colours, slot->ghost);
  }
  slot->used = ++s_tick;
  return slot->missing ? NULL : slot;
}

void console_menu_init(void) {
  console_input_init(&s_input);
  /* The keyboard works in every mode; both ports as joysticks, so a stick
   * in either one drives the menu. */
  ikbd_set_input_mode(IKBD_INPUT_JOYSTICKS);
  memset(s_tiles, 0, sizeof s_tiles);
  load_letter('T');
  show_game(0);
  DPRINTF("menu: ready\n");
}

void console_menu_restart(void) {
  console_input_init(&s_input);
  ikbd_set_input_mode(IKBD_INPUT_JOYSTICKS);
  palette_set(s_palette);
  DPRINTF("menu: new ST session\n");
}

static void act(const console_action_t *a) {
  switch (a->button) {
    case CONSOLE_LEFT:
      if (s_focus > 0) s_focus--;
      break;
    case CONSOLE_RIGHT:
      if (s_focus < s_count - 1) s_focus++;
      break;
    case CONSOLE_FIRE:
      s_fires++;
      break;
    default:
      break;
  }
  DPRINTF("menu: %s%s at %c %d\n", k_names[a->button], a->fast ? " (fast)" : "",
          s_letter, s_focus + 1);
}

static void read_controls(void) {
  uint32_t now = now_ms();
  ikbd_key_event_t k;
  while (ikbd_pop_key(&k)) {
    console_input_key(&s_input, k.scancode, k.is_press, now);
  }
  ikbd_joystick_t j0, j1;
  ikbd_read_joystick(0, &j0);
  ikbd_read_joystick(1, &j1);
  console_input_sticks(&s_input, (uint8_t)(j0.state | j1.state), now);
  console_action_t actions[6];
  unsigned n = console_input_poll(&s_input, now, actions, 6);
  for (unsigned i = 0; i < n; i++) act(&actions[i]);
}

/* `s` cut to fit `width` pixels of the 8-pixel font, with a final '.'. */
static void fit(char *out, size_t size, const char *s, int width) {
  int max = width / 8;
  snprintf(out, size, "%s", s);
  if ((int)strlen(out) > max && max > 1) {
    out[max - 1] = '.';
    out[max] = 0;
  }
}

static void draw_row(void) {
  int first = s_focus > 0 ? s_focus - 1 : 0;
  for (int i = 0; i < TILES_SHOWN && first + i < s_count; i++) {
    int k = first + i, x = ROW_X + i * TILE_PITCH;
    tile_slot_t *t = tile_for(k);
    bool focused = k == s_focus;
    if (t) {
      console_draw_tile(t->colours, t->ghost, x, ROW_Y,
                        focused && s_has_shown && s_shown.id == s_ids[k],
                        s_ground, s_quiet);
    } else {
      console_draw_tile_waiting(x, ROW_Y, s_ground, s_quiet);
    }
    if (focused) {
      console_draw_frame(x, ROW_Y, CONSOLE_TILE_W, CONSOLE_TILE_H, 15);
    }
  }
}

static void draw_hero(void) {
  if (!s_has_shown) return;
  int scale = strlen(s_shown.title) <= TITLE_2X_CHARS ? 2 : 1;
  int title_y = HERO_TEXT_Y - 8 * scale;
  if (s_hero_picture) {
    console_draw_picture_rows(s_hero, HERO_ROWS, 0);
    console_draw_dither(0, title_y - 10, W, HERO_TEXT_Y - title_y + 10,
                        s_ground);
    fb_fill_rect(0, HERO_TEXT_Y, W, HERO_ROWS - HERO_TEXT_Y, s_ground);
    console_draw_dither(0, HERO_TEXT_Y - 4, W, 4, s_ground);
  }
  console_draw_text(s_shown.title, 8, title_y, scale, 15, s_ground);
  char facts[48], line[48];
  if (s_shown.year) {
    snprintf(facts, sizeof facts, "%u %s", (unsigned)s_shown.year,
             s_shown.publisher);
  } else {
    snprintf(facts, sizeof facts, "%s", s_shown.publisher);
  }
  int disk_w = (int)strlen(s_shown.disk) * 8;
  fit(line, sizeof line, facts, W - 24 - disk_w);
  console_draw_text(line, 8, HERO_FACTS_Y, 1, 15, -1);
  console_draw_text(s_shown.disk, W - 8 - disk_w, HERO_FACTS_Y, 1, s_quiet,
                    -1);
}

static void draw(void) {
  fb_chunked_clear(s_ground);
  draw_row();
  /* the hero over the top, so nothing of the row reaches above it */
  fb_fill_rect(0, 0, W, ROW_Y - 4, s_ground);
  draw_hero();
}

void console_menu_frame(void) {
  read_controls();
  show_game(s_focus);
  draw();
  fb_publish();
}
