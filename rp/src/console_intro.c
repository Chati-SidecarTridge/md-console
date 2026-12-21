/**
 * File: console_intro.c
 * Description: the power-on intro's motion (console_intro.h). Each hop is a
 *              ball's: a parabola whose height shrinks with the square of
 *              its duration, so the hops slow and lower as one fall would.
 *              Sideways it moves at a steady speed from one turn to the next
 *              and turns sharply, as a ball off a wall: the first hop comes
 *              in from off the left edge to the right wall, and from then on
 *              each turn falls nearer the centre, within the walls.
 */
#include "console_intro.h"

#define HOP0_MS 1200    /* the first hop; each next one lasts 3/4 of it */
#define HOP0_HEIGHT 60  /* pixels; each next one 9/16 of it (the square) */
#define SWING_KEEP 70   /* each turn's distance from the centre, in percent
                           of the one before (the first: the right wall) */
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

/* The sideways place of turn k (0: the start, off the left edge; 1: the
 * right wall; the last hop's end: the centre between the walls). */
static int turn(int k, int w, int x_min, int x_max) {
  int cx = (x_min + x_max) / 2;
  if (k == 0) return -w;
  if (k >= CONSOLE_INTRO_HOPS) return cx;
  int a = x_max - cx;
  for (int i = 1; i < k; i++) a = a * SWING_KEEP / 100;
  return k & 1 ? cx + a : cx - a;
}

uint32_t console_intro_rest_ms(void) {
  uint32_t start, dur;
  int height;
  hop(CONSOLE_INTRO_HOPS, &start, &dur, &height);
  return start;
}

uint32_t console_intro_ms(void) { return console_intro_rest_ms() + HOLD_MS; }

/* A step of the YM's volume a hop: its steps are logarithmic, so this
 * already halves the thud's loudness about every two hops. */
int console_intro_thud(int k) { return k < 0 ? 15 : k > 14 ? 1 : 15 - k; }

console_intro_pos_t console_intro_at(uint32_t ms, int w, int h, int x_min, int x_max,
                                     int screen_h) {
  console_intro_pos_t p;
  int rest = (screen_h - h) / 2;
  p.x = (x_min + x_max) / 2;
  p.y = rest;
  p.landed = CONSOLE_INTRO_HOPS;
  p.done = ms >= console_intro_ms();
  for (int k = 0; k < CONSOLE_INTRO_HOPS; k++) {
    uint32_t start, dur;
    int height;
    hop(k, &start, &dur, &height);
    if (ms >= start + dur) continue;
    /* u in 0..1024 through the hop; sideways at a steady speed. */
    int u = (int)((ms - start) * 1024u / dur);
    int from = turn(k, w, x_min, x_max), to = turn(k + 1, w, x_min, x_max);
    p.x = from + (to - from) * u / 1024;
    p.y = rest - (int)((int64_t)height * 4 * u * (1024 - u) / (1024 * 1024));
    p.landed = k;
    break;
  }
  return p;
}
