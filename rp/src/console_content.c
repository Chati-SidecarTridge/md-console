/**
 * File: console_content.c
 * Description: md-console's content on the card (console_content.h).
 */
#include "console_content.h"

#include <stdio.h>
#include <string.h>

#include "debug.h"
#include "ff.h"

#define INDEX_HEADER 16u
#define RECORD_BYTES 96u
#define PIC_HEADER 16u
#define TILE_HEADER 16u
#define PATH_MAX_LEN 96

static char s_folder[64] = "/console";

void console_content_init(const char *folder) {
  if (folder && folder[0]) {
    snprintf(s_folder, sizeof s_folder, "%s", folder);
  }
}

static bool read_at(const char *path, uint32_t offset, void *buf,
                    unsigned len) {
  FIL f;
  if (f_open(&f, path, FA_READ) != FR_OK) return false;
  UINT got = 0;
  bool ok = f_lseek(&f, offset) == FR_OK && f_read(&f, buf, len, &got) == FR_OK &&
            got == len;
  f_close(&f);
  return ok;
}

static void index_path(char letter, char *path) {
  snprintf(path, PATH_MAX_LEN, "%s/INDEX/%c.IDX", s_folder, letter);
}

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t le32(const uint8_t *p) {
  return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
         (uint32_t)p[3] << 24;
}

int console_index_count(char letter) {
  char path[PATH_MAX_LEN];
  uint8_t head[INDEX_HEADER];
  index_path(letter, path);
  if (!read_at(path, 0, head, sizeof head)) return -1;
  if (memcmp(head, "MDCI", 4) != 0 || le16(head + 8) != RECORD_BYTES) {
    DPRINTF("content: %s is not an index\n", path);
    return -1;
  }
  return le16(head + 6);
}

/* A fixed-width text field, NUL-terminated. */
static void text_field(char *dst, const uint8_t *src, unsigned n) {
  memcpy(dst, src, n);
  dst[n] = 0;
}

bool console_index_record(char letter, unsigned k, console_game_t *out) {
  char path[PATH_MAX_LEN];
  uint8_t r[RECORD_BYTES];
  index_path(letter, path);
  if (!read_at(path, INDEX_HEADER + k * RECORD_BYTES, r, sizeof r)) return false;
  out->id = le32(r);
  text_field(out->title, r + 4, 40);
  text_field(out->publisher, r + 44, 24);
  text_field(out->disk, r + 68, 20);
  out->year = le16(r + 88);
  out->disks = r[90];
  out->flags = r[91];
  out->menu_id = le32(r + 92);
  return true;
}

bool console_picture_load(uint32_t id, const char *kind, unsigned first_row,
                          unsigned rows, uint8_t *packed,
                          uint16_t palette[16]) {
  char path[PATH_MAX_LEN];
  snprintf(path, sizeof path, "%s/%s/%08lX.%s", s_folder,
           strcmp(kind, "MNU") == 0 ? "MENU" : "GAME", (unsigned long)id, kind);
  FIL f;
  if (f_open(&f, path, FA_READ) != FR_OK) return false;
  uint8_t head[PIC_HEADER + 32];
  UINT got = 0;
  bool ok = f_read(&f, head, sizeof head, &got) == FR_OK && got == sizeof head &&
            memcmp(head, "MDCP", 4) == 0;
  if (ok) {
    for (int k = 0; k < 16; k++) palette[k] = le16(head + PIC_HEADER + 2 * k);
    uint32_t at = PIC_HEADER + 32 + first_row * CONSOLE_PIC_ROW_BYTES;
    UINT len = rows * CONSOLE_PIC_ROW_BYTES;
    ok = f_lseek(&f, at) == FR_OK && f_read(&f, packed, len, &got) == FR_OK &&
         got == len;
  }
  f_close(&f);
  return ok;
}

bool console_tile_load(uint32_t id, uint8_t colours[CONSOLE_TILE_BYTES],
                       uint8_t ghost[CONSOLE_TILE_BYTES]) {
  char path[PATH_MAX_LEN];
  snprintf(path, sizeof path, "%s/GAME/%08lX.TIL", s_folder, (unsigned long)id);
  FIL f;
  if (f_open(&f, path, FA_READ) != FR_OK) return false;
  uint8_t head[TILE_HEADER];
  UINT got = 0;
  bool ok = f_read(&f, head, sizeof head, &got) == FR_OK && got == sizeof head &&
            memcmp(head, "MDCT", 4) == 0 &&
            f_read(&f, colours, CONSOLE_TILE_BYTES, &got) == FR_OK &&
            got == CONSOLE_TILE_BYTES &&
            f_read(&f, ghost, CONSOLE_TILE_BYTES, &got) == FR_OK &&
            got == CONSOLE_TILE_BYTES;
  f_close(&f);
  return ok;
}
