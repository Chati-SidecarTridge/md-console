/**
 * File: console_menu.c
 * Description: md-console's menu (console_menu.h): browsing by letter. The
 *              focused game's title screen as the hero, its palette the
 *              screen's; the rail of every letter, the current one in white;
 *              where the focus is in its letter; a row of the letter's
 *              tiles, the focused one in colour, the others as ghosts in its
 *              colours. Up and down change letter, left and right move
 *              through it; the controls are read once a frame and logged.
 */
#include "console_menu.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "console_content.h"
#include "console_draw.h"
#include "console_input.h"
#include "console_layout.h"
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
#define HERO_TEXT_Y 104 /* the title's band ends here, the facts below it */
#define HERO_FACTS_Y 108
/* Below the hero: the rail, where the focus is, the row. */
#define RAIL_Y 125
#define COUNT_Y 137
#define ROW_Y 150
#define ROW_TOP 146 /* the row's band, the focus frame included */
#define ROW_BOTTOM 192
#define ROW_SLIDE 52 /* a new letter's row slides in from this far */
#define TITLE_2X_CHARS 19 /* 2x fits 19 characters across the screen */
#define HERO_DWELL_MS 120 /* the hero follows a focus that stays this long */

#define MAX_LETTER_GAMES 320 /* S, the largest letter, holds 295 */
#define TILE_CACHE 6         /* the tiles on screen, one more while scrolling */

typedef struct {
  uint32_t id;
  bool loaded;
  bool missing;
  uint32_t used;
  uint8_t colours[CONSOLE_TILE_BYTES];
  uint8_t ghost[CONSOLE_TILE_BYTES];
} tile_slot_t;

static console_input_t s_input;
static int s_counts[CONSOLE_LETTERS]; /* -1: the letter's index is not here */
static uint16_t s_focus_of[CONSOLE_LETTERS];
static int s_li;                      /* the letter in view */
static int s_count;                   /* its games (0 when its index is not here) */
static uint32_t s_ids[MAX_LETTER_GAMES];
static uint8_t s_flags[MAX_LETTER_GAMES];
static int s_focus;
static int s_scroll, s_slide;
static uint32_t s_focus_at; /* when the focus last changed */
static uint32_t s_fires;

static console_game_t s_shown; /* the game in the hero */
static bool s_has_shown;
static uint8_t s_hero[HERO_ROWS * CONSOLE_PIC_ROW_BYTES];
static bool s_hero_picture;
static uint16_t s_palette[16];
static uint8_t s_ground = 0, s_quiet = 7;

static tile_slot_t s_tiles[TILE_CACHE];
static uint32_t s_tick;

static const char *const k_names[] = {"UP", "DOWN", "LEFT", "RIGHT", "FIRE"};
/* Until a picture brings its own: greys, white at 15. */
static const uint16_t k_grey[16] = {0x000, 0x111, 0x222, 0x333, 0x444, 0x555,
                                    0x666, 0x222, 0x333, 0x444, 0x555, 0x666,
                                    0x111, 0x222, 0x333, 0x777};

static uint32_t now_ms(void) { return to_ms_since_boot(get_absolute_time()); }

static char letter(void) { return console_rail_letter(s_li); }

/* The letter in view: its ids and flags in one pass, its focus as left. */
static void enter_letter(int li) {
  s_li = li;
  s_count = s_counts[li] > 0
                ? console_index_load(letter(), s_ids, s_flags, MAX_LETTER_GAMES)
                : 0;
  if (s_count < 0) s_count = 0;
  s_focus = s_focus_of[li] < s_count ? s_focus_of[li] : 0;
  s_scroll = console_row_scroll(s_focus);
  s_focus_at = now_ms();
  DPRINTF("menu: letter %c, %d games\n", letter(), s_count);
}

static void set_palette(const uint16_t *p) {
  memcpy(s_palette, p, sizeof s_palette);
  s_palette[15] = 0x777;
  palette_set(s_palette);
  console_palette_roles(s_palette, &s_ground, &s_quiet);
}

static void show_game(int k) {
  if (k < 0 || k >= s_count) {
    if (s_has_shown) {
      s_has_shown = false;
      set_palette(k_grey);
    }
    return;
  }
  if (s_has_shown && s_shown.id == s_ids[k]) return;
  if (!console_index_record(letter(), (unsigned)k, &s_shown)) return;
  s_has_shown = true;
  uint16_t pal[16];
  s_hero_picture = (s_shown.flags & CONSOLE_HAS_TITLE) &&
                   console_picture_load(s_shown.id, "PIC", HERO_FIRST_ROW,
                                        HERO_ROWS, s_hero, pal);
  set_palette(s_hero_picture ? pal : k_grey);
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
  memset(s_focus_of, 0, sizeof s_focus_of);
  int first = -1;
  for (int i = 0; i < CONSOLE_LETTERS; i++) {
    s_counts[i] = console_index_count(console_rail_letter(i));
    if (first < 0 && s_counts[i] > 0) first = i;
  }
  set_palette(k_grey);
  /* Start at A when it is there, else at the first letter that is. */
  enter_letter(s_counts[1] > 0 ? 1 : first >= 0 ? first : 1);
  show_game(s_focus);
  DPRINTF("menu: ready\n");
}

void console_menu_restart(void) {
  console_input_init(&s_input);
  ikbd_set_input_mode(IKBD_INPUT_JOYSTICKS);
  palette_set(s_palette);
  DPRINTF("menu: new ST session\n");
}

static void act(const console_action_t *a, uint32_t now) {
  int focus = s_focus, li = s_li;
  switch (a->button) {
    case CONSOLE_LEFT:
      if (s_focus > 0) s_focus--;
      break;
    case CONSOLE_RIGHT:
      if (s_focus < s_count - 1) s_focus++;
      break;
    case CONSOLE_UP:
    case CONSOLE_DOWN: {
      int to = s_li + (a->button == CONSOLE_UP ? -1 : 1);
      if (to >= 0 && to < CONSOLE_LETTERS) {
        s_focus_of[s_li] = (uint16_t)s_focus;
        enter_letter(to);
        s_slide = a->button == CONSOLE_UP ? -ROW_SLIDE : ROW_SLIDE;
      }
      break;
    }
    case CONSOLE_FIRE:
      s_fires++;
      break;
  }
  if (s_focus != focus || s_li != li) s_focus_at = now;
  DPRINTF("menu: %s%s at %c %d\n", k_names[a->button], a->fast ? " (fast)" : "",
          letter(), s_count ? s_focus + 1 : 0);
}

static void read_controls(uint32_t now) {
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
  for (unsigned i = 0; i < n; i++) act(&actions[i], now);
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
  int y = ROW_Y + s_slide;
  if (s_counts[s_li] < 0) { /* the letter's list is on its way */
    for (int i = 0; i < 5; i++) {
      console_draw_tile_waiting(CONSOLE_ROW_X + i * CONSOLE_TILE_PITCH, y,
                                s_ground, s_quiet);
    }
    return;
  }
  int first, last;
  console_row_visible(s_scroll, s_count, W, &first, &last);
  for (int k = first; k <= last; k++) {
    int x = CONSOLE_ROW_X + k * CONSOLE_TILE_PITCH - s_scroll;
    tile_slot_t *t = tile_for(k);
    bool focused = k == s_focus;
    if (t) {
      console_draw_tile(t->colours, t->ghost, x, y,
                        focused && s_has_shown && s_shown.id == s_ids[k],
                        s_ground, s_quiet);
    } else {
      console_draw_tile_waiting(x, y, s_ground, s_quiet);
    }
    if (focused) console_draw_frame(x, y, CONSOLE_TILE_W, CONSOLE_TILE_H, 15);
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

/* Every letter, the one in view in white; a letter whose list is not on the
 * card yet is faint. */
static void draw_rail(void) {
  for (int i = 0; i < CONSOLE_LETTERS; i++) {
    int x = console_rail_x(i, W);
    char s[2] = {console_rail_letter(i), 0};
    if (i == s_li) {
      fb_fill_rect(x - 2, RAIL_Y - 2, 11, 11, 15);
      console_draw_text(s, x, RAIL_Y, 1, s_ground, -1);
    } else {
      console_draw_text(s, x, RAIL_Y, 1, s_quiet, -1);
      if (s_counts[i] < 0) console_draw_dither(x, RAIL_Y, 8, 8, s_ground);
    }
  }
}

/* Where the focus is in its letter: a count, and a bar with its place. */
static void draw_position(void) {
  char text[24];
  if (s_counts[s_li] < 0) {
    snprintf(text, sizeof text, "Getting the list");
  } else {
    snprintf(text, sizeof text, "%d of %d", s_count ? s_focus + 1 : 0, s_count);
  }
  int end = console_draw_text(text, 8, COUNT_Y, 1, 15, -1);
  int bx = end + 8, bw = W - 8 - bx;
  if (s_count > 4 && bw > 8) {
    console_draw_dither(bx, COUNT_Y + 3, bw, 1, s_quiet);
    int mx, mw;
    console_bar_marker(s_focus, s_count, bw, &mx, &mw);
    fb_fill_rect(bx + mx, COUNT_Y + 2, mw, 3, 15);
  }
}

static void draw(void) {
  fb_chunked_clear(s_ground);
  draw_row();
  /* the row's band only: a row sliding in stops at its edges */
  fb_fill_rect(0, 0, W, ROW_TOP, s_ground);
  fb_fill_rect(0, ROW_BOTTOM, W, FB_CHUNKED_H - ROW_BOTTOM, s_ground);
  draw_hero();
  draw_rail();
  draw_position();
}

void console_menu_frame(void) {
  uint32_t now = now_ms();
  read_controls(now);
  s_scroll = console_ease(s_scroll, console_row_scroll(s_focus));
  s_slide = console_ease(s_slide, 0);
  /* The hero follows a focus that has stayed, and never while a direction
   * is held: browsing fast loads no pictures. */
  if (!console_input_holding(&s_input) && now - s_focus_at >= HERO_DWELL_MS) {
    show_game(s_focus);
  }
  draw();
  fb_publish();
}
