/**
 * File: console_draw.c
 * Description: md-console's drawing into the chunky buffer (console_draw.h).
 */
#include "console_draw.h"

#include <string.h>

#include "console_content.h"
#include "fb_chunked.h"
#include "fb_font.h"

extern const struct FB_FONT font8x8; /* defined in fb.c */

#define W FB_CHUNKED_W
#define H FB_CHUNKED_H

static inline void put(int x, int y, uint8_t c) {
  if ((unsigned)x < W && (unsigned)y < H) fb_chunked_buffer[y * W + x] = c;
}

void console_draw_picture_rows(const uint8_t *packed, int rows, int y) {
  for (int r = 0; r < rows; r++) {
    int dy = y + r;
    if ((unsigned)dy >= H) continue;
    uint8_t *dst = &fb_chunked_buffer[dy * W];
    const uint8_t *src = packed + r * CONSOLE_PIC_ROW_BYTES;
    for (int i = 0; i < CONSOLE_PIC_ROW_BYTES; i++) {
      dst[2 * i] = src[i] >> 4;
      dst[2 * i + 1] = src[i] & 15u;
    }
  }
}

/* One glyph of font8x8 (8 bytes a glyph, bit 0 the leftmost pixel). */
static const unsigned char *glyph(char ch) {
  int k = (unsigned char)ch;
  if (k < font8x8.first_char || k >= font8x8.first_char + font8x8.num_chars) {
    k = '?';
  }
  return font8x8.data + (k - font8x8.first_char) * 8;
}

static void glyph_pass(const char *s, int x, int y, int scale, uint8_t colour,
                       bool ring) {
  for (; *s; s++, x += 8 * scale) {
    const unsigned char *g = glyph(*s);
    for (int r = 0; r < 8; r++) {
      for (int b = 0; b < 8; b++) {
        if (!(g[r] >> b & 1u)) continue;
        for (int v = 0; v < scale; v++) {
          for (int u = 0; u < scale; u++) {
            int px = x + b * scale + u, py = y + r * scale + v;
            if (ring) {
              for (int j = -1; j <= 1; j++) {
                for (int i = -1; i <= 1; i++) put(px + i, py + j, colour);
              }
            } else {
              put(px, py, colour);
            }
          }
        }
      }
    }
  }
}

int console_draw_text(const char *s, int x, int y, int scale, uint8_t colour,
                      int outline) {
  if (outline >= 0) glyph_pass(s, x, y, scale, (uint8_t)outline, true);
  glyph_pass(s, x, y, scale, colour, false);
  return x + (int)strlen(s) * 8 * scale;
}

void console_draw_dither(int x, int y, int w, int h, uint8_t colour) {
  for (int j = y; j < y + h; j++) {
    for (int i = x + ((j + x) & 1); i < x + w; i += 2) put(i, j, colour);
  }
}

static const uint8_t k_bayer[16] = {0, 8,  2, 10, 12, 4,  14, 6,
                                    3, 11, 1, 9,  15, 7, 13, 5};

static inline uint8_t nibble(const uint8_t *packed, int k) {
  return (k & 1) ? (packed[k >> 1] & 15u) : (packed[k >> 1] >> 4);
}

void console_draw_tile(const uint8_t *colours, const uint8_t *ghost, int x,
                       int y, bool in_colour, uint8_t ground, uint8_t quiet) {
  for (int j = 0; j < CONSOLE_TILE_H; j++) {
    int py = y + j;
    if ((unsigned)py >= H) continue;
    for (int i = 0; i < CONSOLE_TILE_W; i++) {
      int px = x + i;
      if ((unsigned)px >= W) continue;
      int k = j * CONSOLE_TILE_W + i;
      uint8_t c;
      if (in_colour) {
        c = nibble(colours, k);
      } else {
        /* on when 1.5 + 14.5 g / 15 > bayer + 0.5, in integers */
        int g = nibble(ghost, k);
        c = 29 * g + 30 > 30 * k_bayer[(j & 3) * 4 + (i & 3)] ? quiet : ground;
      }
      fb_chunked_buffer[py * W + px] = c;
    }
  }
}

void console_draw_tile_waiting(int x, int y, uint8_t ground, uint8_t quiet) {
  for (int j = 0; j < CONSOLE_TILE_H; j++) {
    for (int i = 0; i < CONSOLE_TILE_W; i++) {
      bool edge = j == 0 || j == CONSOLE_TILE_H - 1 || i == 0 ||
                  i == CONSOLE_TILE_W - 1;
      bool dot = ((i + j) & 1) == 0 &&
                 (j == 1 || j == CONSOLE_TILE_H - 2 || i == 1 ||
                  i == CONSOLE_TILE_W - 2);
      put(x + i, y + j, edge || dot ? quiet : ground);
    }
  }
}

void console_draw_frame(int x, int y, int w, int h, uint8_t colour) {
  for (int i = x - 2; i < x + w + 2; i++) {
    put(i, y - 2, colour);
    put(i, y + h + 1, colour);
  }
  for (int j = y - 2; j < y + h + 2; j++) {
    put(x - 2, j, colour);
    put(x + w + 1, j, colour);
  }
}

/* Brightness of an ST colour word (3 bits a channel), 0..1000. */
static int luma(uint16_t w) {
  int r = (w >> 8) & 7, g = (w >> 4) & 7, b = w & 7;
  return (299 * r + 587 * g + 114 * b) / 7;
}

void console_palette_roles(const uint16_t palette[16], uint8_t *ground,
                           uint8_t *quiet) {
  int dark = 0, best = -1, best_gap = 1 << 30;
  for (int k = 1; k < 15; k++) {
    if (luma(palette[k]) < luma(palette[dark])) dark = k;
  }
  for (int k = 0; k < 15; k++) {
    if ((palette[k] & 0x777u) == (palette[dark] & 0x777u)) continue;
    /* mid-brightness: 110 of 255 */
    int gap = luma(palette[k]) - 431;
    if (gap < 0) gap = -gap;
    if (gap < best_gap) {
      best_gap = gap;
      best = k;
    }
  }
  *ground = (uint8_t)dark;
  *quiet = (uint8_t)(best >= 0 ? best : 15);
}
