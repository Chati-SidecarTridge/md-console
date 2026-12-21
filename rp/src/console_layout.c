/**
 * File: console_layout.c
 * Description: Where things go on md-console's browsing screen
 *              (console_layout.h).
 */
#include "console_layout.h"

#define TILE_W 64

int console_row_scroll(int focus) {
  return focus > 0 ? (focus - 1) * CONSOLE_TILE_PITCH : 0;
}

/* Tile k's left edge on screen at a scroll. */
static int tile_x(int k, int scroll) {
  return CONSOLE_ROW_X + k * CONSOLE_TILE_PITCH - scroll;
}

int console_row_visible(int scroll, int count, int screen_w, int *first,
                        int *last) {
  int lo = 0;
  while (lo < count && tile_x(lo, scroll) + TILE_W <= 0) lo++;
  int hi = lo - 1;
  while (hi + 1 < count && tile_x(hi + 1, scroll) < screen_w) hi++;
  *first = lo;
  *last = hi;
  return hi >= lo ? hi - lo + 1 : 0;
}

int console_ease(int now, int target) {
  if (now == target) return now;
  int gap = target - now, step = gap / 3;
  if (step == 0) step = gap > 0 ? 1 : -1;
  return now + step;
}

void console_bar_marker(int focus, int count, int bar_w, int *x, int *w) {
  int mw = count > 0 ? bar_w * 4 / count : bar_w;
  if (mw < 3) mw = 3;
  if (mw > bar_w) mw = bar_w;
  int span = count > 1 ? count - 1 : 1;
  *w = mw;
  *x = (bar_w - mw) * (focus < 0 ? 0 : focus > span ? span : focus) / span;
}

char console_rail_letter(int i) { return i == 0 ? '0' : (char)('A' + i - 1); }

int console_rail_x(int i, int screen_w) {
  int left = (screen_w - CONSOLE_LETTERS * CONSOLE_RAIL_PITCH) / 2 + 2;
  return left + i * CONSOLE_RAIL_PITCH;
}

/* One channel of an ST word: its 3-bit value, shifted. */
static int channel(uint16_t c, int shift) { return (c >> shift) & 7; }

void console_fade_out(uint16_t pal[16]) {
  for (int k = 0; k < 15; k++) {
    uint16_t c = 0;
    for (int shift = 0; shift <= 8; shift += 4) {
      int v = channel(pal[k], shift) - 3;
      c |= (uint16_t)((v > 0 ? v : 0) << shift);
    }
    pal[k] = c;
  }
}

void console_fade_in(uint16_t pal[16], const uint16_t target[16]) {
  for (int k = 0; k < 15; k++) {
    uint16_t c = 0;
    for (int shift = 0; shift <= 8; shift += 4) {
      int t = channel(target[k], shift), v = channel(pal[k], shift) + 3;
      /* at the target, its own nibble, the STE's fourth bit with it */
      c |= (uint16_t)(v >= t ? (target[k] & (0xF << shift)) : v << shift);
    }
    pal[k] = c;
  }
  pal[15] = target[15];
}

int console_ahead_letters(int li, const int *counts, int letters, int n, int dir, int *out) {
  int got = 0;
  int step = dir < 0 ? -1 : 1;
  for (int i = li + step; i >= 0 && i < letters && got < n; i += step) {
    if (counts[i] > 0) out[got++] = i;
  }
  return got;
}
