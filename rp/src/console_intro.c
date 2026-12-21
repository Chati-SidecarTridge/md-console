/**
 * File: console_intro.c
 * Description: the power-on intro's motion (console_intro.h). Each hop is a
 *              ball's: a parabola whose height shrinks with the square of
 *              its duration, so the hops slow and lower as one fall would.
 *              Sideways the logo eases from one turn to the next, each turn
 *              nearer the centre, the first from off the left edge.
 */
#include "console_intro.h"

#define HOP0_MS 1200    /* the first hop; each next one lasts 3/4 of it */
#define HOP0_HEIGHT 60  /* pixels; each next one 9/16 of it (the square) */
#define SWING0 150      /* the first turn's distance right of the centre */
#define SWING_KEEP 55   /* each next turn's distance, in percent */
#define HOLD_MS 1000    /* still in the centre before the menu */

/* Hop k: when it starts, how long it lasts, how high it goes. */
static void hop(int k, uint32_t *start, uint32_t *dur, int *height) {
  uint32_t s = 0, d = HOP0_MS;
  int ht = HOP0_HEIGHT;
  for (int i = 0; i < k; i++) {
    s += d;
    d = d * 3 / 4;
    ht = ht * 9 / 16;
  }
  *start = s;
  *dur = d;
  *height = ht;
}

/* The sideways place of turn k (0: the start, off the left edge; the last
 * hop's end: the centre), for a logo whose centred place is cx. */
static int turn(int k, int cx, int w) {
  if (k == 0) return -w;
  if (k >= CONSOLE_INTRO_HOPS) return cx;
  int a = SWING0;
  for (int i = 1; i < k; i++) a = a * SWING_KEEP / 100;
  return k & 1 ? cx + a : cx - a;
}

uint32_t console_intro_ms(void) {
  uint32_t start, dur;
  int height;
  hop(CONSOLE_INTRO_HOPS, &start, &dur, &height);
  return start + HOLD_MS;
}

/* A step of the YM's volume a hop: its steps are logarithmic, so this
 * already halves the thud's loudness about every two hops. */
int console_intro_thud(int k) { return k < 0 ? 15 : k > 14 ? 1 : 15 - k; }

console_intro_pos_t console_intro_at(uint32_t ms, int w, int h, int screen_w, int screen_h) {
  console_intro_pos_t p;
  int cx = (screen_w - w) / 2, rest = (screen_h - h) / 2;
  p.x = cx;
  p.y = rest;
  p.landed = CONSOLE_INTRO_HOPS;
  p.done = ms >= console_intro_ms();
  for (int k = 0; k < CONSOLE_INTRO_HOPS; k++) {
    uint32_t start, dur;
    int height;
    hop(k, &start, &dur, &height);
    if (ms >= start + dur) continue;
    /* u in 0..1024 through the hop; the sideways move eased in and out. */
    int u = (int)((ms - start) * 1024u / dur);
    int ease = u * u / 1024 * (3 * 1024 - 2 * u) / 1024;
    int from = turn(k, cx, w), to = turn(k + 1, cx, w);
    p.x = from + (to - from) * ease / 1024;
    p.y = rest - (int)((int64_t)height * 4 * u * (1024 - u) / (1024 * 1024));
    p.landed = k;
    break;
  }
  return p;
}
