// units: rp/src/console_intro.c
/* The power-on intro's motion: it starts off the left edge on the middle
 * line, comes in to the right wall and never leaves the screen again, turns
 * nearer the centre each time, hops lower each time, lands in the centre,
 * holds there, and ends. */
#include "console_intro.h"

#include "test.h"

#define W 256
#define H 64
#define SH 200
#define X_MIN (-4)      /* the artwork's columns 4..251 against the edges */
#define X_MAX (320 - 1 - 251)

int main(void) {
  int cx = (X_MIN + X_MAX) / 2, rest = (SH - H) / 2;

  console_intro_pos_t p = console_intro_at(0, W, H, X_MIN, X_MAX, SH);
  CHECK_EQ(p.x, -W);
  CHECK_EQ(p.y, rest);
  CHECK_EQ(p.landed, 0);
  CHECK(!p.done);

  /* Through the motion, a millisecond at a time: the hops land in order,
   * each one lower than the one before, never below the middle line; the
   * turns alternate sides of the centre, each nearer it. */
  int landed = 0, top[CONSOLE_INTRO_HOPS], turn_x[CONSOLE_INTRO_HOPS];
  for (int k = 0; k < CONSOLE_INTRO_HOPS; k++) top[k] = rest;
  uint32_t total = console_intro_ms();
  uint32_t ms;
  bool in = false;
  for (ms = 0; ms < total; ms++) {
    p = console_intro_at(ms, W, H, X_MIN, X_MAX, SH);
    CHECK(p.y <= rest);
    if (p.x >= X_MIN) in = true;
    if (in) CHECK(p.x >= X_MIN && p.x <= X_MAX); /* in, it stays in */
    CHECK(p.landed == landed || p.landed == landed + 1);
    if (p.landed > landed) {
      turn_x[landed] = p.x; /* where the hop that just ended put it */
      landed = p.landed;
    }
    if (p.landed < CONSOLE_INTRO_HOPS && p.y < top[p.landed]) top[p.landed] = p.y;
    if (p.done) break;
  }
  CHECK_EQ(landed, CONSOLE_INTRO_HOPS);
  for (int k = 1; k < CONSOLE_INTRO_HOPS; k++) {
    CHECK(top[k] > top[k - 1]); /* lower */
    CHECK(console_intro_thud(k) <= console_intro_thud(k - 1));
  }
  CHECK(top[0] < rest - 40); /* the first hop is a real one */
  CHECK_EQ(turn_x[0], X_MAX);  /* it comes in to the right wall */
  for (int k = 0; k + 1 < CONSOLE_INTRO_HOPS; k++) {
    int a = turn_x[k] - cx, b = turn_x[k + 1] - cx;
    CHECK((a > 0) != (b > 0)); /* the other side */
    CHECK(b * b < a * a);       /* nearer the centre */
  }
  CHECK(console_intro_thud(0) <= 15 && console_intro_thud(CONSOLE_INTRO_HOPS - 1) >= 1);

  /* Landed: in the centre, still, for the hold; then done, about 5 s in. */
  p = console_intro_at(total - 1, W, H, X_MIN, X_MAX, SH);
  CHECK_EQ(p.x, cx);
  CHECK_EQ(p.y, rest);
  CHECK(!p.done);
  CHECK(console_intro_at(total, W, H, X_MIN, X_MAX, SH).done);
  CHECK(total >= 4500 && total <= 5500);
  CHECK_EQ(console_intro_at(console_intro_rest_ms(), W, H, X_MIN, X_MAX, SH).landed,
           CONSOLE_INTRO_HOPS); /* the hold starts as the last hop lands */
  CHECK(console_intro_at(console_intro_rest_ms() - 1, W, H, X_MIN, X_MAX, SH).landed <
        CONSOLE_INTRO_HOPS);
  TEST_END();
}
