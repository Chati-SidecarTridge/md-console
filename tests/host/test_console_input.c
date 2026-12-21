// units: rp/src/console_input.c
/* The menu's controls: what the arrows, space and the sticks give, polled
 * once a frame (every 20 ms) as the menu does: a press at once, the repeat
 * after 300 ms, left and right faster the longer they are held, up and down
 * at a steady pace, fire once a press, keys and sticks together, and the
 * millisecond counter wrapping. */
#include <string.h>

#include "console_input.h"
#include "ikbd_demux.h"
#include "test.h"

/* Polls every 20 ms from `from` to `to` (exclusive); counts the actions of
 * `button`, the fast ones and the time of the last. */
typedef struct {
  unsigned count, fast, others;
  uint32_t first, last;
} tally_t;

static tally_t run(console_input_t *in, uint32_t from, uint32_t to,
                   console_button_t button) {
  tally_t t;
  memset(&t, 0, sizeof t);
  for (uint32_t now = from; now != to; now += 20u) {
    console_action_t a[4];
    unsigned n = console_input_poll(in, now, a, 4);
    for (unsigned i = 0; i < n; i++) {
      if (a[i].button != button) {
        t.others++;
        continue;
      }
      if (t.count == 0) t.first = now;
      t.count++;
      t.last = now;
      if (a[i].fast) t.fast++;
    }
  }
  return t;
}

static void press_once(void) {
  console_input_t in;
  console_input_init(&in);
  console_input_key(&in, CONSOLE_SCAN_RIGHT, true, 1000);
  tally_t t = run(&in, 1000, 1280, CONSOLE_RIGHT); /* before the delay */
  CHECK_EQ(t.count, 1u);
  CHECK_EQ(t.first, 1000u);
  console_input_key(&in, CONSOLE_SCAN_RIGHT, false, 1280);
  t = run(&in, 1280, 3000, CONSOLE_RIGHT);
  CHECK_EQ(t.count, 0u);
}

static void left_right_speed_up(void) {
  console_input_t in;
  console_input_init(&in);
  console_input_key(&in, CONSOLE_SCAN_LEFT, true, 0);
  /* First second: the press, then every 120 ms from 300 ms. */
  tally_t t = run(&in, 0, 1000, CONSOLE_LEFT);
  CHECK_EQ(t.count, 1u + 6u); /* 0, 300, 420, 540, 660, 780, 900 */
  CHECK_EQ(t.fast, 0u);
  /* Second second: every 60 ms, fast. */
  t = run(&in, 1000, 2000, CONSOLE_LEFT);
  CHECK(t.count >= 15u && t.count <= 18u);
  CHECK(t.fast >= 14u);
  /* Then every frame (the first frames still wait out a 60 ms gap). */
  t = run(&in, 2000, 3000, CONSOLE_LEFT);
  CHECK(t.count >= 47u && t.count <= 50u);
  CHECK_EQ(t.fast, t.count);
}

static void up_down_steady(void) {
  console_input_t in;
  console_input_init(&in);
  console_input_key(&in, CONSOLE_SCAN_DOWN, true, 0);
  tally_t t = run(&in, 0, 3000, CONSOLE_DOWN);
  /* 0, then 300 and every 160 ms (150 ms, met at the next frame). */
  CHECK(t.count >= 17u && t.count <= 20u);
  CHECK_EQ(t.fast, 0u);
}

static void fire_once_a_press(void) {
  console_input_t in;
  console_input_init(&in);
  console_input_key(&in, CONSOLE_SCAN_FIRE, true, 0);
  tally_t t = run(&in, 0, 2000, CONSOLE_FIRE);
  CHECK_EQ(t.count, 1u);
  /* The stick's fire while space is held: still the same press. */
  console_input_sticks(&in, IKBD_JOY_FIRE, 2000);
  t = run(&in, 2000, 2100, CONSOLE_FIRE);
  CHECK_EQ(t.count, 0u);
  console_input_key(&in, CONSOLE_SCAN_FIRE, false, 2100);
  console_input_sticks(&in, 0, 2120);
  console_input_sticks(&in, IKBD_JOY_FIRE, 2140);
  t = run(&in, 2140, 2400, CONSOLE_FIRE);
  CHECK_EQ(t.count, 1u);
}

static void keys_and_sticks(void) {
  console_input_t in;
  console_input_init(&in);
  /* The stick right, then the key right as well: one direction held. */
  console_input_sticks(&in, IKBD_JOY_RIGHT, 0);
  console_input_key(&in, CONSOLE_SCAN_RIGHT, true, 100);
  tally_t t = run(&in, 0, 280, CONSOLE_RIGHT);
  CHECK_EQ(t.count, 1u);
  /* The stick lets go; the key still holds: the repeat goes on, no new
   * first action. */
  console_input_sticks(&in, 0, 280);
  t = run(&in, 280, 500, CONSOLE_RIGHT);
  CHECK(t.count <= 2u);
  console_input_key(&in, CONSOLE_SCAN_RIGHT, false, 500);
  t = run(&in, 500, 1500, CONSOLE_RIGHT);
  CHECK_EQ(t.count, 0u);
  /* A second direction pressed while one is held takes over. */
  console_input_key(&in, CONSOLE_SCAN_UP, true, 2000);
  console_input_sticks(&in, IKBD_JOY_LEFT, 2100);
  t = run(&in, 2100, 2300, CONSOLE_LEFT);
  CHECK_EQ(t.count, 1u);
  CHECK_EQ(t.others, 1u); /* UP's own first action, at 2100 */
  /* Other keys are not controls. */
  console_input_t other;
  console_input_init(&other);
  console_input_key(&other, 0x1C, true, 0); /* Return */
  console_action_t a[4];
  CHECK_EQ(console_input_poll(&other, 0, a, 4), 0u);
}

static void quick_taps(void) {
  /* Pressed and released between two polls (Hatari's keypress, or a frame
   * that ran late): every tap still acts once. */
  console_input_t in;
  console_input_init(&in);
  console_input_key(&in, CONSOLE_SCAN_RIGHT, true, 0);
  console_input_key(&in, CONSOLE_SCAN_RIGHT, false, 5);
  console_input_key(&in, CONSOLE_SCAN_FIRE, true, 6);
  console_input_key(&in, CONSOLE_SCAN_FIRE, false, 8);
  console_action_t a[4];
  unsigned n = console_input_poll(&in, 20, a, 4);
  CHECK_EQ(n, 2u);
  CHECK_EQ(a[0].button, CONSOLE_FIRE);
  CHECK_EQ(a[1].button, CONSOLE_RIGHT);
  CHECK_EQ(console_input_poll(&in, 1000, a, 4), 0u);
  /* Three taps of one direction between two polls: three actions. */
  for (uint32_t t = 2000; t < 2006; t += 2) {
    console_input_key(&in, CONSOLE_SCAN_DOWN, true, t);
    console_input_key(&in, CONSOLE_SCAN_DOWN, false, t + 1);
  }
  n = console_input_poll(&in, 2020, a, 4);
  CHECK_EQ(n, 3u);
  /* More than a poll takes: the rest at the next one. */
  for (uint32_t t = 3000; t < 3012; t += 2) {
    console_input_key(&in, CONSOLE_SCAN_RIGHT, true, t);
    console_input_key(&in, CONSOLE_SCAN_RIGHT, false, t + 1);
  }
  CHECK_EQ(console_input_poll(&in, 3020, a, 4), 4u);
  CHECK_EQ(console_input_poll(&in, 3040, a, 4), 2u);
}

static void holding(void) {
  console_input_t in;
  console_input_init(&in);
  CHECK(!console_input_holding(&in));
  console_input_key(&in, CONSOLE_SCAN_DOWN, true, 0);
  CHECK(console_input_holding(&in));
  console_input_sticks(&in, IKBD_JOY_LEFT, 10);
  console_input_key(&in, CONSOLE_SCAN_DOWN, false, 20);
  CHECK(console_input_holding(&in));
  console_input_sticks(&in, IKBD_JOY_FIRE, 30); /* fire is not a direction */
  CHECK(!console_input_holding(&in));
}

static void counter_wraps(void) {
  console_input_t in;
  console_input_init(&in);
  uint32_t start = 0xFFFFFF00u; /* the millisecond counter wraps 256 ms on */
  console_input_key(&in, CONSOLE_SCAN_RIGHT, true, start);
  tally_t t = run(&in, start, start + 1000u, CONSOLE_RIGHT);
  CHECK_EQ(t.count, 7u);
}

/* Letter keys by their place: QWERTY (UK 3, USA 0), QWERTZ (Germany 1,
 * Switzerland 7 and 8: Y and Z swapped), AZERTY (France 2: A/Q, Z/W, M
 * beside L); digits to 0; the arrows and the rest to nothing. */
static void key_rows(void) {
  CHECK_EQ(console_key_row(0x1E, 3), 'A');
  CHECK_EQ(console_key_row(0x32, 3), 'M');
  CHECK_EQ(console_key_row(0x15, 3), 'Y');
  CHECK_EQ(console_key_row(0x2C, 0), 'Z');
  CHECK_EQ(console_key_row(0x19, 3), 'P');
  CHECK_EQ(console_key_row(0x26, 3), 'L');
  CHECK_EQ(console_key_row(0x02, 3), '0'); /* 1 */
  CHECK_EQ(console_key_row(0x0B, 1), '0'); /* 0 */
  CHECK_EQ(console_key_row(0x15, 1), 'Z');
  CHECK_EQ(console_key_row(0x2C, 1), 'Y');
  CHECK_EQ(console_key_row(0x15, 8), 'Z');
  CHECK_EQ(console_key_row(0x2C, 7), 'Y');
  CHECK_EQ(console_key_row(0x10, 2), 'A');
  CHECK_EQ(console_key_row(0x1E, 2), 'Q');
  CHECK_EQ(console_key_row(0x11, 2), 'Z');
  CHECK_EQ(console_key_row(0x2C, 2), 'W');
  CHECK_EQ(console_key_row(0x27, 2), 'M');
  CHECK_EQ(console_key_row(0x32, 2), 0);
  CHECK_EQ(console_key_row(0x27, 3), 0); /* ; on QWERTY */
  CHECK_EQ(console_key_row(CONSOLE_SCAN_UP, 3), 0);
  CHECK_EQ(console_key_row(CONSOLE_SCAN_FIRE, 3), 0);
  CHECK_EQ(console_key_row(CONSOLE_SCAN_MUSIC, 3), 0);
  CHECK_EQ(console_key_row(CONSOLE_SCAN_RANDOM, 3), 0);
  CHECK_EQ(console_key_row(0x1C, 3), 0); /* Return */
  int letters = 0;
  for (int s = 0; s < 128; s++) letters += console_key_row((uint8_t)s, 3) >= 'A';
  CHECK_EQ(letters, 26);
  /* What the search box types: digits as digits, space, letters as above. */
  CHECK_EQ(console_key_char(0x02, 3), '1');
  CHECK_EQ(console_key_char(0x0A, 3), '9');
  CHECK_EQ(console_key_char(0x0B, 3), '0');
  CHECK_EQ(console_key_char(CONSOLE_SCAN_FIRE, 3), ' ');
  CHECK_EQ(console_key_char(0x1E, 3), 'A');
  CHECK_EQ(console_key_char(0x15, 1), 'Z');
  CHECK_EQ(console_key_char(CONSOLE_SCAN_RETURN, 3), 0);
  CHECK_EQ(console_key_char(CONSOLE_SCAN_TAB, 3), 0);
}

int main(void) {
  key_rows();
  press_once();
  left_right_speed_up();
  up_down_steady();
  fire_once_a_press();
  keys_and_sticks();
  quick_taps();
  holding();
  counter_wraps();
  TEST_END();
}
