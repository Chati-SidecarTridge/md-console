/**
 * File: console_intro.h
 * Description: the power-on intro's motion: the SidecarTridge logo swings
 *              in from the left, left and right, each swing shorter, and
 *              hops like a ball at each turn, each hop lower, until it rests
 *              in the centre, still for a second. Plain C, no SDK, timed in
 *              milliseconds so a slow frame does not slow it
 *              (tests/host/test_console_intro.c).
 */
#ifndef CONSOLE_INTRO_H
#define CONSOLE_INTRO_H

#include <stdbool.h>
#include <stdint.h>

#define CONSOLE_INTRO_HOPS 6 /* the hops, the last one landing in the centre */

typedef struct {
  int x, y;   /* the logo's top left on the screen (it may be off the edges) */
  int landed; /* the hops landed so far, 0..CONSOLE_INTRO_HOPS */
  bool done;  /* the hold after the last hop is over */
} console_intro_pos_t;

/* Where the logo is `ms` after the intro started, for a w x h logo on a
 * screen_w x screen_h screen. */
console_intro_pos_t console_intro_at(uint32_t ms, int w, int h, int screen_w, int screen_h);

/* How loud hop k's landing is (k from 0), 1..15: softer as the hops shrink. */
int console_intro_thud(int k);

/* The whole intro, the last hop's hold included, in milliseconds. */
uint32_t console_intro_ms(void);

#endif /* CONSOLE_INTRO_H */
