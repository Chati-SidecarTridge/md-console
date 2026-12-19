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
#define PIC_VERSION 2u  /* the ground and quiet colours at bytes 11 and 12 */
#define TILE_VERSION 2u /* the ghost as a mask */
#define PATH_MAX_LEN CONSOLE_PATH_MAX
#define TUNE_HEADER 80u
#define TUNES_MAX 99u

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

void console_content_file_path(const char *name, char path[CONSOLE_PATH_MAX]) {
  snprintf(path, PATH_MAX_LEN, "%s/%s", s_folder, name);
}

void console_index_path(char letter, char path[CONSOLE_PATH_MAX]) {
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
  console_index_path(letter, path);
  if (!read_at(path, 0, head, sizeof head)) return -1;
  if (memcmp(head, "MDCI", 4) != 0 || le16(head + 8) != RECORD_BYTES) {
    DPRINTF("content: %s is not an index\n", path);
    return -1;
  }
  return le16(head + 6);
}

int console_index_load(char letter, uint32_t *ids, uint8_t *flags, int max) {
  char path[PATH_MAX_LEN];
  console_index_path(letter, path);
  FIL f;
  if (f_open(&f, path, FA_READ) != FR_OK) return -1;
  /* Records 4 at a time (384 bytes of core 0's 4 KB stack), one open for
   * the letter. */
  uint8_t buf[4 * RECORD_BYTES];
  UINT got = 0;
  int n = -1;
  if (f_read(&f, buf, INDEX_HEADER, &got) == FR_OK && got == INDEX_HEADER &&
      memcmp(buf, "MDCI", 4) == 0 && le16(buf + 8) == RECORD_BYTES) {
    int count = le16(buf + 6);
    if (count > max) count = max;
    n = 0;
    while (n < count) {
      int batch = count - n < 4 ? count - n : 4;
      if (f_read(&f, buf, (UINT)batch * RECORD_BYTES, &got) != FR_OK ||
          got != (UINT)batch * RECORD_BYTES) {
        break;
      }
      for (int i = 0; i < batch; i++, n++) {
        ids[n] = le32(buf + i * RECORD_BYTES);
        flags[n] = buf[i * RECORD_BYTES + 91];
      }
    }
  }
  f_close(&f);
  return n;
}

/* A fixed-width text field, NUL-terminated. */
static void text_field(char *dst, const uint8_t *src, unsigned n) {
  memcpy(dst, src, n);
  dst[n] = 0;
}

bool console_index_record(char letter, unsigned k, console_game_t *out) {
  char path[PATH_MAX_LEN];
  uint8_t r[RECORD_BYTES];
  console_index_path(letter, path);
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
                          uint16_t palette[16], console_roles_t *roles) {
  char path[PATH_MAX_LEN];
  snprintf(path, sizeof path, "%s/%s/%08lX.%s", s_folder,
           strcmp(kind, "MNU") == 0 ? "MENU" : "GAME", (unsigned long)id, kind);
  FIL f;
  if (f_open(&f, path, FA_READ) != FR_OK) return false;
  uint8_t head[PIC_HEADER + 32];
  UINT got = 0;
  bool ok = f_read(&f, head, sizeof head, &got) == FR_OK && got == sizeof head &&
            memcmp(head, "MDCP", 4) == 0 && le16(head + 4) == PIC_VERSION &&
            head[11] < 16 && head[12] < 16;
  if (ok) {
    for (int k = 0; k < 16; k++) palette[k] = le16(head + PIC_HEADER + 2 * k);
    roles->ground = head[11];
    roles->quiet = head[12];
    uint32_t at = PIC_HEADER + 32 + first_row * CONSOLE_PIC_ROW_BYTES;
    UINT len = rows * CONSOLE_PIC_ROW_BYTES;
    ok = f_lseek(&f, at) == FR_OK && f_read(&f, packed, len, &got) == FR_OK &&
         got == len;
  }
  f_close(&f);
  return ok;
}

bool console_tile_load(uint32_t id, uint8_t colours[CONSOLE_TILE_BYTES],
                       uint8_t ghost[CONSOLE_GHOST_BYTES]) {
  char path[PATH_MAX_LEN];
  snprintf(path, sizeof path, "%s/GAME/%08lX.TIL", s_folder, (unsigned long)id);
  FIL f;
  if (f_open(&f, path, FA_READ) != FR_OK) return false;
  uint8_t head[TILE_HEADER];
  UINT got = 0;
  bool ok = f_read(&f, head, sizeof head, &got) == FR_OK && got == sizeof head &&
            memcmp(head, "MDCT", 4) == 0 && le16(head + 4) == TILE_VERSION &&
            f_read(&f, colours, CONSOLE_TILE_BYTES, &got) == FR_OK &&
            got == CONSOLE_TILE_BYTES &&
            f_read(&f, ghost, CONSOLE_GHOST_BYTES, &got) == FR_OK &&
            got == CONSOLE_GHOST_BYTES;
  f_close(&f);
  return ok;
}

/* ---- Tunes ---- */

static FIL s_tune;
static bool s_tune_open;

static void tune_path(unsigned n, char *path) {
  snprintf(path, PATH_MAX_LEN, "%s/MUSIC/%02u.YMR", s_folder, n);
}

unsigned console_tune_count(void) {
  unsigned n = 0;
  char path[PATH_MAX_LEN];
  FILINFO info;
  while (n < TUNES_MAX) {
    tune_path(n + 1, path);
    if (f_stat(path, &info) != FR_OK) break;
    n++;
  }
  return n;
}

bool console_tune_open(unsigned n, console_tune_t *out) {
  if (s_tune_open) {
    f_close(&s_tune);
    s_tune_open = false;
  }
  char path[PATH_MAX_LEN];
  tune_path(n, path);
  if (f_open(&s_tune, path, FA_READ) != FR_OK) return false;
  s_tune_open = true;
  uint8_t head[TUNE_HEADER];
  UINT got = 0;
  if (f_read(&s_tune, head, TUNE_HEADER, &got) != FR_OK || got != TUNE_HEADER ||
      memcmp(head, "MDCY", 4) != 0 || le16(head + 6) != 50) {
    DPRINTF("content: %s is not a tune\n", path);
    f_close(&s_tune);
    s_tune_open = false;
    return false;
  }
  out->frames = le32(head + 8);
  text_field(out->name, head + 16, 32);
  text_field(out->author, head + 48, 32);
  return true;
}

unsigned console_tune_read(uint8_t *frames, unsigned max) {
  if (!s_tune_open) return 0;
  UINT got = 0;
  if (f_read(&s_tune, frames, max * CONSOLE_TUNE_REGS, &got) != FR_OK) return 0;
  return got / CONSOLE_TUNE_REGS;
}
