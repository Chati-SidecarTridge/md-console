/**
 * File: console_input.c
 * Description: The menu's controls (console_input.h): the keyboard's
 *              arrows and space and both joystick ports as four directions
 *              and fire, with the held direction's repeat.
 */
#include "console_input.h"

#include <stddef.h>
#include <string.h>

#include "ikbd_demux.h" /* IKBD_JOY_* */

static int button_of_scancode(uint8_t scancode) {
  switch (scancode) {
    case CONSOLE_SCAN_UP:
      return CONSOLE_UP;
    case CONSOLE_SCAN_DOWN:
      return CONSOLE_DOWN;
    case CONSOLE_SCAN_LEFT:
      return CONSOLE_LEFT;
    case CONSOLE_SCAN_RIGHT:
      return CONSOLE_RIGHT;
    case CONSOLE_SCAN_FIRE:
      return CONSOLE_FIRE;
    default:
      return -1;
  }
}

static uint8_t directions_of_stick(uint8_t state) {
  uint8_t d = 0;
  if (state & IKBD_JOY_UP) d |= 1u << CONSOLE_UP;
  if (state & IKBD_JOY_DOWN) d |= 1u << CONSOLE_DOWN;
  if (state & IKBD_JOY_LEFT) d |= 1u << CONSOLE_LEFT;
  if (state & IKBD_JOY_RIGHT) d |= 1u << CONSOLE_RIGHT;
  return d;
}

/* Time comparisons that survive the millisecond counter wrapping. */
static bool reached(uint32_t now, uint32_t at) {
  return (int32_t)(now - at) >= 0;
}

/* The held set changed: each newly closed direction gives its first action
 * at the next poll and takes over the repeat; if the repeating one opened,
 * another still held carries on repeating, without a new first action. */
static void update_held(console_input_t *in, uint8_t before,
                        uint32_t now_ms) {
  uint8_t now_held = in->keys | in->stick;
  uint8_t pressed = now_held & (uint8_t)~before;
  for (int b = 0; b < (int)CONSOLE_DIRECTIONS; b++) {
    if (pressed & (1u << b)) {
      if (in->pending[b] < 255u) in->pending[b]++;
      in->held = (int8_t)b;
      in->held_since = now_ms;
      in->next_at = now_ms + CONSOLE_REPEAT_DELAY_MS;
    }
  }
  if (in->held >= 0 && !(now_held & (1u << in->held))) {
    in->held = -1;
    for (int b = 0; b < (int)CONSOLE_DIRECTIONS; b++) {
      if (now_held & (1u << b)) {
        in->held = (int8_t)b;
        in->held_since = now_ms;
        in->next_at = now_ms + CONSOLE_REPEAT_DELAY_MS;
        break;
      }
    }
  }
}

void console_input_init(console_input_t *in) {
  in->keys = 0;
  in->stick = 0;
  memset(in->pending, 0, sizeof in->pending);
  in->fire_key = false;
  in->fire_stick = false;
  in->held = -1;
  in->held_since = 0;
  in->next_at = 0;
}

void console_input_key(console_input_t *in, uint8_t scancode, bool press,
                       uint32_t now_ms) {
  int b = button_of_scancode(scancode);
  if (b < 0) return;
  if (b == CONSOLE_FIRE) {
    if (press && !in->fire_key && !in->fire_stick &&
        in->pending[CONSOLE_FIRE] < 255u) {
      in->pending[CONSOLE_FIRE]++;
    }
    in->fire_key = press;
    return;
  }
  uint8_t before = in->keys | in->stick;
  if (press) {
    in->keys |= (uint8_t)(1u << b);
  } else {
    in->keys &= (uint8_t)~(1u << b);
  }
  update_held(in, before, now_ms);
}

void console_input_sticks(console_input_t *in, uint8_t state,
                          uint32_t now_ms) {
  bool fire = (state & IKBD_JOY_FIRE) != 0;
  if (fire && !in->fire_stick && !in->fire_key &&
      in->pending[CONSOLE_FIRE] < 255u) {
    in->pending[CONSOLE_FIRE]++;
  }
  in->fire_stick = fire;
  uint8_t before = in->keys | in->stick;
  in->stick = directions_of_stick(state);
  update_held(in, before, now_ms);
}

/* The gap before the next repeat of `b`, held since `since`, at `now`. */
static uint32_t repeat_gap(int b, uint32_t since, uint32_t now) {
  if (b == CONSOLE_UP || b == CONSOLE_DOWN) return CONSOLE_REPEAT_UPDOWN_MS;
  uint32_t held_for = now - since;
  if (held_for < 1000u) return 120u;
  if (held_for < 2000u) return 60u;
  return CONSOLE_REPEAT_FASTEST_MS;
}

bool console_input_holding(const console_input_t *in) {
  return (in->keys | in->stick) != 0;
}

unsigned console_input_poll(console_input_t *in, uint32_t now_ms,
                            console_action_t *out, unsigned max) {
  unsigned n = 0;
  /* Every press since the last poll, once each, even if already released;
   * what does not fit in `max` waits for the next poll. Fire first. */
  static const int order[] = {CONSOLE_FIRE, CONSOLE_UP, CONSOLE_DOWN,
                              CONSOLE_LEFT, CONSOLE_RIGHT};
  for (unsigned i = 0; i < sizeof order / sizeof order[0]; i++) {
    int b = order[i];
    while (in->pending[b] && n < max) {
      out[n].button = (console_button_t)b;
      out[n].fast = false;
      n++;
      in->pending[b]--;
    }
  }
  /* The held direction's repeat: one per poll at most, so a late poll does
   * not burst. */
  if (in->held >= 0 && reached(now_ms, in->next_at) && n < max) {
    uint32_t gap = repeat_gap(in->held, in->held_since, now_ms);
    out[n].button = (console_button_t)in->held;
    out[n].fast = gap <= 60u;
    n++;
    in->next_at = now_ms + gap;
  }
  return n;
}

char console_key_row(uint8_t scancode, uint8_t country) {
  /* The letters by their place on a QWERTY keyboard, from scancode $10. */
  static const char k_qwerty[0x33 - 0x10] = {
      'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', 0,   0,   0,   0,   'A', 'S', 'D',
      'F', 'G', 'H', 'J', 'K', 'L', 0,   0,   0,   0,   0,   'Z', 'X', 'C', 'V', 'B', 'N', 'M'};
  if (scancode >= 0x02 && scancode <= 0x0B) return '0'; /* 1..9, 0 */
  bool qwertz = country == CONSOLE_COUNTRY_GERMANY || country == CONSOLE_COUNTRY_SWISS_GERMAN ||
                country == CONSOLE_COUNTRY_SWISS_FRENCH;
  bool azerty = country == CONSOLE_COUNTRY_FRANCE;
  if (qwertz && scancode == 0x15) return 'Z';
  if (qwertz && scancode == 0x2C) return 'Y';
  if (azerty) {
    switch (scancode) {
      case 0x10: return 'A';
      case 0x11: return 'Z';
      case 0x1E: return 'Q';
      case 0x2C: return 'W';
      case 0x27: return 'M';
      case 0x32: return 0; /* the comma */
      default: break;
    }
  }
  if (scancode < 0x10 || scancode >= 0x33) return 0;
  return k_qwerty[scancode - 0x10];
}

char console_key_char(uint8_t scancode, uint8_t country) {
  if (scancode >= 0x02 && scancode <= 0x0A) return (char)('1' + scancode - 0x02);
  if (scancode == 0x0B) return '0';
  if (scancode == CONSOLE_SCAN_FIRE) return ' ';
  char c = console_key_row(scancode, country);
  return c >= 'A' ? c : 0;
}
