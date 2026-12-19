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
/* The template's 6x8 font, for the menu's smaller text (md-gpu-demo had it
 * before it moved to font8x8; defined here, its only user). */
#include "font6x8.h"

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

/* One glyph of a font (a byte a row, bit 0 the leftmost pixel). */
static const unsigned char *glyph(const struct FB_FONT *f, char ch) {
  int k = (unsigned char)ch;
  if (k < f->first_char || k >= f->first_char + f->num_chars) {
    k = '?';
  }
  return f->data + (k - f->first_char) * f->h;
}

static void glyph_pass(const struct FB_FONT *f, const char *s, int x, int y,
                       int scale, uint8_t colour, bool ring) {
  for (; *s; s++, x += f->w * scale) {
    const unsigned char *g = glyph(f, *s);
    for (int r = 0; r < f->h; r++) {
      for (int b = 0; b < f->w; b++) {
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
  if (outline >= 0) glyph_pass(&font8x8, s, x, y, scale, (uint8_t)outline, true);
  glyph_pass(&font8x8, s, x, y, scale, colour, false);
  return x + (int)strlen(s) * 8 * scale;
}

int console_draw_small(const char *s, int x, int y, uint8_t colour) {
  glyph_pass(&font6x8, s, x, y, 1, colour, false);
  return x + (int)strlen(s) * CONSOLE_SMALL_W;
}

void console_draw_dither(int x, int y, int w, int h, uint8_t colour) {
  for (int j = y; j < y + h; j++) {
    for (int i = x + ((j + x) & 1); i < x + w; i += 2) put(i, j, colour);
  }
}

static inline uint8_t nibble(const uint8_t *packed, int k) {
  return (k & 1) ? (packed[k >> 1] & 15u) : (packed[k >> 1] >> 4);
}

static inline bool ghost_bit(const uint8_t *mask, int k) {
  return (mask[k >> 3] << (k & 7)) & 0x80u;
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
        c = ghost_bit(ghost, k) ? quiet : ground; /* dithered on the server */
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
