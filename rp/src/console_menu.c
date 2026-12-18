/**
 * File: console_menu.c
 * Description: md-console's menu (console_menu.h). For now its skeleton: the
 *              controls read once a frame and logged, and a frame with a
 *              cursor that the four directions move and fire marks, so the
 *              input can be seen working on the ST and in EmuMD.
 */
#include "console_menu.h"

#include <stdint.h>

#include "console_input.h"
#include "debug.h"
#include "fb.h"
#include "fb_blit.h"
#include "fb_chunked.h"
#include "fb_font.h"
#include "ikbd.h"
#include "pico/time.h"

extern const struct FB_FONT font8x8; /* defined in fb.c */

/* The template's default palette: index 0 white, 15 black. */
#define COLOUR_TEXT 0u
#define COLOUR_GROUND 15u
#define COLOUR_CURSOR 1u

#define GRID_COLS 8
#define GRID_ROWS 5
#define CELL_W 36
#define CELL_H 28
#define GRID_X ((FB_CHUNKED_W - GRID_COLS * CELL_W) / 2)
#define GRID_Y 32

static console_input_t s_input;
static int s_col, s_row;
static uint32_t s_fires;

static const char *const k_names[] = {"UP", "DOWN", "LEFT", "RIGHT", "FIRE"};

static uint32_t now_ms(void) { return to_ms_since_boot(get_absolute_time()); }

void console_menu_init(void) {
  font_set_font(&font8x8);
  console_input_init(&s_input);
  /* The keyboard works in every mode; both ports as joysticks, so a stick
   * in either one drives the menu. */
  ikbd_set_input_mode(IKBD_INPUT_JOYSTICKS);
  s_col = 0;
  s_row = 0;
  s_fires = 0;
  DPRINTF("menu: ready\n");
}

void console_menu_restart(void) {
  console_input_init(&s_input);
  ikbd_set_input_mode(IKBD_INPUT_JOYSTICKS);
  s_col = 0;
  s_row = 0;
  DPRINTF("menu: new ST session\n");
}

static void act(const console_action_t *a) {
  switch (a->button) {
    case CONSOLE_UP:
      if (s_row > 0) s_row--;
      break;
    case CONSOLE_DOWN:
      if (s_row < GRID_ROWS - 1) s_row++;
      break;
    case CONSOLE_LEFT:
      if (s_col > 0) s_col--;
      break;
    case CONSOLE_RIGHT:
      if (s_col < GRID_COLS - 1) s_col++;
      break;
    case CONSOLE_FIRE:
      s_fires++;
      break;
  }
  DPRINTF("menu: %s%s at %d,%d\n", k_names[a->button], a->fast ? " (fast)" : "",
          s_col, s_row);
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

static void draw(void) {
  fb_chunked_clear(COLOUR_GROUND);
  font_set_color(COLOUR_TEXT);
  font_move(8, 12);
  font_print("md-console");
  for (int r = 0; r < GRID_ROWS; r++) {
    for (int c = 0; c < GRID_COLS; c++) {
      int x = GRID_X + c * CELL_W, y = GRID_Y + r * CELL_H;
      bool here = c == s_col && r == s_row;
      fb_fill_rect(x + 2, y + 2, CELL_W - 4, CELL_H - 4,
                   here ? COLOUR_CURSOR : COLOUR_GROUND);
      if (!here) {
        fb_fill_rect(x + 2, y + 2, CELL_W - 4, 1, COLOUR_TEXT);
        fb_fill_rect(x + 2, y + CELL_H - 3, CELL_W - 4, 1, COLOUR_TEXT);
        fb_fill_rect(x + 2, y + 2, 1, CELL_H - 4, COLOUR_TEXT);
        fb_fill_rect(x + CELL_W - 3, y + 2, 1, CELL_H - 4, COLOUR_TEXT);
      }
    }
  }
  /* Fire flashes the cursor's cell white on every other press. */
  if (s_fires & 1u) {
    fb_fill_rect(GRID_X + s_col * CELL_W + 6, GRID_Y + s_row * CELL_H + 6,
                 CELL_W - 12, CELL_H - 12, COLOUR_TEXT);
  }
  font_move(8, 186);
  font_print("Arrows or stick move, fire acts");
}

void console_menu_frame(void) {
  read_controls();
  draw();
  fb_publish();
}
