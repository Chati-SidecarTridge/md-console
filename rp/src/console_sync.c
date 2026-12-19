/**
 * File: console_sync.c
 * Description: md-console's cache kept in step with the host
 *              (console_sync.h): the catalogue's update, the recency file and
 *              the removal of the oldest files. The decisions are
 *              console_cache.c's; this does the card's and the network's part.
 */
#include "console_sync.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aconfig.h"
#include "cart_shared.h"
#include "constants.h"
#include "console_cache.h"
#include "console_content.h"
#include "console_net.h"
#include "debug.h"
#include "ff.h"

#define RETRY_MS 30000u        /* a failed update is tried again after this */
#define SAVE_EVERY_MS 300000u  /* RECENT.BIN at most this stale */
#define RECORD 128u            /* an index record (the layout's version 2) */
#define INDEX_HEADER 16u

typedef enum {
  SYNC_WAIT,    /* for the network, or for the retry time */
  SYNC_CATALOG, /* CATALOG.NEW on its way */
  SYNC_LETTER,  /* the next changed letter's INDEX/<L>.NEW */
  SYNC_TUNES,   /* MUSIC/TUNES.NEW */
  SYNC_DONE,
} sync_state_t;

static sync_state_t s_state = SYNC_WAIT;
static bool s_fetching;
static uint32_t s_retry_at;
static console_catalog_t s_fresh;
static uint32_t s_letters; /* still to fetch, bit per letter */
static bool s_tunes;
static int s_letter = -1;  /* the one on its way, -1 none */

/* The recency table lives in the cartridge window's free arena
 * (cart_shared.h), RP-only memory: 3.6 KB the heap keeps. */
_Static_assert(sizeof(console_recency_t) <= CART_RECENCY_SIZE,
               "the recency table outgrew its place in the window");
#define s_recency                                                            \
  (*(console_recency_t *)((uint8_t *)__rom_in_ram_start__ + CART_RECENCY_OFFSET))
static bool s_recency_due;
static uint32_t s_saved_at;

static uint64_t s_free;    /* the card's free bytes, as counted */
static bool s_free_known;
static uint64_t s_margin;

static void path_of(const char *name, char *path) {
  console_content_file_path(name, path);
}

/* ---- The recency file ---- */

/* RECENT.BIN through a small buffer on the stack, 32 entries a write. */
static void save_recency(uint32_t now) {
  uint8_t buf[8 * 32];
  char path[CONSOLE_PATH_MAX];
  path_of("RECENT.BIN", path);
  FIL f;
  UINT put = 0;
  if (f_open(&f, path, FA_WRITE | FA_CREATE_ALWAYS) == FR_OK) {
    console_recency_save_header(&s_recency, buf);
    f_write(&f, buf, 8, &put);
    for (int i = 0; i < s_recency.count; i += 32) {
      int n = s_recency.count - i < 32 ? s_recency.count - i : 32;
      for (int k = 0; k < n; k++) console_recency_save_entry(&s_recency, i + k, buf + 8 * k);
      f_write(&f, buf, (UINT)(8 * n), &put);
    }
    f_close(&f);
  }
  s_recency.dirty = false;
  s_recency_due = false;
  s_saved_at = now;
}

void console_sync_seen(uint32_t id, bool save) {
  console_recency_touch(&s_recency, id);
  if (save) s_recency_due = true;
}

void console_sync_played(uint32_t id) {
  console_recency_pin(&s_recency, id);
  s_recency_due = true;
}

void console_sync_init(void) {
  uint8_t e[8];
  char path[CONSOLE_PATH_MAX];
  path_of("RECENT.BIN", path);
  FIL f;
  UINT got = 0;
  console_recency_init(&s_recency);
  if (f_open(&f, path, FA_READ) == FR_OK) {
    int n = -1;
    if (f_read(&f, e, 8, &got) == FR_OK && got == 8) n = console_recency_load_header(&s_recency, e);
    for (int i = 0; i < n && f_read(&f, e, 8, &got) == FR_OK && got == 8; i++) {
      console_recency_load_entry(&s_recency, i, e);
    }
    f_close(&f);
    if (n < 0) DPRINTF("sync: RECENT.BIN unreadable\n");
  }
  SettingsConfigEntry *m = settings_find_entry(aconfig_getContext(), ACONFIG_PARAM_CACHE_FREE);
  s_margin = (uint64_t)(m ? atoi(m->value) : 64) * 1024u * 1024u;
  DPRINTF("sync: %u games in RECENT.BIN, keep %lu MB free\n", (unsigned)s_recency.count,
          (unsigned long)(s_margin >> 20));
}

/* ---- Free space and removal ---- */

void console_sync_wrote(uint32_t bytes) {
  s_free = s_free > bytes ? s_free - bytes : 0;
}

static void count_free(void) {
  DWORD clusters = 0;
  FATFS *fs = NULL;
  if (f_getfree("0:", &clusters, &fs) == FR_OK && fs) {
    s_free = (uint64_t)clusters * fs->csize * 512u;
    s_free_known = true;
    DPRINTF("sync: %lu MB free on the card\n", (unsigned long)(s_free >> 20));
  }
}

static uint32_t hex_id(const char *name, char *ext) {
  uint32_t v = 0;
  for (int i = 0; i < 8; i++) {
    char c = name[i];
    int d = c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    if (d < 0) return 0;
    v = v << 4 | (uint32_t)d;
  }
  if (name[8] != '.') return 0;
  snprintf(ext, 4, "%s", name + 9);
  return v;
}

/* One batch of the oldest cached files offered from every shard of one
 * folder; a played game's disks (pinned) are never offered. */
static void offer_folder(console_evict_t *e, const char *top) {
  char path[CONSOLE_PATH_MAX];
  path_of(top, path);
  DIR shards, files;
  FILINFO fi;
  if (f_opendir(&shards, path) != FR_OK) return;
  while (f_readdir(&shards, &fi) == FR_OK && fi.fname[0]) {
    if (!(fi.fattrib & AM_DIR)) continue;
    char shard[CONSOLE_PATH_MAX];
    snprintf(shard, sizeof shard, "%s/%s", path, fi.fname);
    if (f_opendir(&files, shard) != FR_OK) continue;
    FILINFO ff;
    while (f_readdir(&files, &ff) == FR_OK && ff.fname[0]) {
      char ext[4];
      uint32_t id = hex_id(ff.fname, ext);
      if (!id || console_recency_pinned(&s_recency, id)) continue;
      console_evict_offer(e, id, console_recency_stamp(&s_recency, id), ext);
    }
    f_closedir(&files);
  }
  f_closedir(&shards);
}

/* Below the margin: the oldest batch removed. False when nothing could go. */
static bool remove_oldest(void) {
  static console_evict_t e;
  console_evict_init(&e);
  offer_folder(&e, "GAME");
  offer_folder(&e, "MENU");
  offer_folder(&e, "DISK");
  for (int i = 0; i < e.count; i++) {
    const char *top = strcmp(e.kind[i], "MNU") == 0 ? "MENU"
                      : (e.kind[i][0] == 'D' || strcmp(e.kind[i], "SET") == 0) ? "DISK"
                                                                              : "GAME";
    char path[CONSOLE_PATH_MAX];
    console_item_path(top, e.id[i], e.kind[i], path);
    FILINFO fi;
    if (f_stat(path, &fi) == FR_OK && f_unlink(path) == FR_OK) s_free += fi.fsize;
  }
  DPRINTF("sync: removed %u old files, %lu MB free\n", (unsigned)e.count,
          (unsigned long)(s_free >> 20));
  return e.count > 0;
}

/* ---- The catalogue's update ---- */

static void fail(uint32_t now, const char *what) {
  DPRINTF("sync: %s failed, again in %u s\n", what, (unsigned)(RETRY_MS / 1000));
  s_state = SYNC_WAIT;
  s_retry_at = now + RETRY_MS;
}

/* Every record's id and checksums, for the diff (on the heap while it runs). */
typedef struct {
  uint32_t id, crc[CONSOLE_CRCS];
} brief_t;

static int read_briefs(const char *path, brief_t **out) {
  FIL f;
  uint8_t r[RECORD];
  UINT got = 0;
  *out = NULL;
  if (f_open(&f, path, FA_READ) != FR_OK) return 0;
  int n = 0;
  if (f_read(&f, r, INDEX_HEADER, &got) == FR_OK && got == INDEX_HEADER &&
      memcmp(r, "MDCI", 4) == 0 && (r[8] | r[9] << 8) == RECORD) {
    int count = r[6] | r[7] << 8;
    *out = malloc((size_t)count * sizeof(brief_t) + 1);
    while (*out && n < count && f_read(&f, r, RECORD, &got) == FR_OK && got == RECORD) {
      brief_t *b = &(*out)[n++];
      memcpy(&b->id, r, 4);
      memcpy(b->crc, r + 104, sizeof b->crc);
    }
  }
  f_close(&f);
  return n;
}

/* The game files a letter's new index invalidates, deleted. */
static void drop_changed(const char *old_path, const char *new_path) {
  static const char *const kind[CONSOLE_CRCS] = {"PIC", "PLY", "TIL", "TXT", "MNU"};
  brief_t *olds, *news;
  int no = read_briefs(old_path, &olds), nn = read_briefs(new_path, &news);
  int dropped = 0;
  for (int i = 0; i < nn; i++) {
    for (int k = 0; k < no; k++) {
      if (olds[k].id != news[i].id) continue;
      unsigned files = console_cache_changed(olds[k].crc, news[i].crc);
      for (int c = 0; c < CONSOLE_CRCS; c++) {
        if (!(files & 1u << c)) continue;
        char path[CONSOLE_PATH_MAX];
        console_item_path(c == CONSOLE_CRC_MNU ? "MENU" : "GAME", news[i].id, kind[c], path);
        if (f_unlink(path) == FR_OK) dropped++;
      }
      break;
    }
  }
  free(olds);
  free(news);
  if (dropped) DPRINTF("sync: %d changed files dropped\n", dropped);
}

static bool start_letter(void) {
  while (s_letters) {
    int i = __builtin_ctz(s_letters);
    char c = i == 0 ? '0' : (char)('A' + i - 1);
    char host[32], dest[CONSOLE_PATH_MAX];
    snprintf(host, sizeof host, "console/INDEX/%c.IDX", c);
    console_index_path(c, dest);
    size_t n = strlen(dest);
    memcpy(dest + n - 3, "NEW", 3); /* INDEX/<L>.NEW */
    if (console_net_fetch(host, dest, s_fresh.letter[i].size, s_fresh.letter[i].crc)) {
      s_letter = i;
      s_fetching = true;
      return true;
    }
    return false; /* the download is busy: next pass */
  }
  return false;
}

/* The letter just fetched: changed game files dropped, its index replaced. */
static int finish_letter(void) {
  char c = s_letter == 0 ? '0' : (char)('A' + s_letter - 1);
  char path[CONSOLE_PATH_MAX], fresh[CONSOLE_PATH_MAX];
  console_index_path(c, path);
  snprintf(fresh, sizeof fresh, "%s", path);
  memcpy(fresh + strlen(fresh) - 3, "NEW", 3);
  drop_changed(path, fresh);
  f_unlink(path);
  bool ok = f_rename(fresh, path) == FR_OK;
  DPRINTF("sync: the list of %c updated, %u games\n", c, (unsigned)s_fresh.letter[s_letter].games);
  s_letters &= ~(1u << s_letter);
  return ok ? s_letter : -1;
}

static int step(uint32_t now) {
  if (s_state == SYNC_WAIT) {
    if (console_net_state() != CONSOLE_NET_UP || (int32_t)(now - s_retry_at) < 0) return -1;
    if (!s_free_known) count_free();
    char dest[CONSOLE_PATH_MAX];
    path_of("CATALOG.NEW", dest);
    if (console_net_fetch("console/CATALOG.BIN", dest, 0, 0)) {
      s_fetching = true;
      s_state = SYNC_CATALOG;
    }
    return -1;
  }
  if (s_fetching) {
    console_fetch_t r = console_net_fetch_result();
    if (r == CONSOLE_FETCH_BUSY) return -1;
    s_fetching = false;
    if (r == CONSOLE_FETCH_FAILED) {
      fail(now, s_state == SYNC_CATALOG ? "the catalogue" : "a list");
      return -1;
    }
  }
  if (s_state == SYNC_CATALOG) {
    char path[CONSOLE_PATH_MAX];
    uint8_t data[384];
    path_of("CATALOG.NEW", path);
    FIL f;
    UINT got = 0;
    bool ok = f_open(&f, path, FA_READ) == FR_OK;
    if (ok) {
      f_read(&f, data, sizeof data, &got);
      f_close(&f);
    }
    if (!ok || !console_catalog_parse(data, got, &s_fresh)) {
      f_unlink(path);
      fail(now, "the catalogue (not one)");
      return -1;
    }
    console_catalog_t card;
    bool have = console_catalog_read(&card);
    bool current = have && card.serial == s_fresh.serial;
    s_letters = current ? 0 : console_cache_letters(have ? &card : NULL, &s_fresh, &s_tunes);
    if (current) s_tunes = false;
    for (int i = 0; i < CONSOLE_LETTERS_MAX; i++) { /* and every one missing */
      char c = i == 0 ? '0' : (char)('A' + i - 1);
      if (s_fresh.letter[i].games && console_index_count(c) < 0) s_letters |= 1u << i;
    }
    if (current && !s_letters) {
      f_unlink(path);
      DPRINTF("sync: the catalogue is current (serial %lu)\n", (unsigned long)card.serial);
      s_state = SYNC_DONE;
      return -1;
    }
    DPRINTF("sync: catalogue serial %lu, %d lists to fetch%s\n", (unsigned long)s_fresh.serial,
            __builtin_popcount(s_letters), s_tunes ? ", and the tunes" : "");
    s_state = SYNC_LETTER;
    s_letter = -1;
    start_letter();
    return -1;
  }
  if (s_state == SYNC_LETTER) {
    int done = -1;
    if (s_letter >= 0) {
      done = finish_letter();
      s_letter = -1;
    }
    if (!s_letters) {
      s_state = SYNC_TUNES;
      char dest[CONSOLE_PATH_MAX];
      path_of("MUSIC/TUNES.NEW", dest);
      if (s_tunes && console_net_fetch("console/MUSIC/TUNES.IDX", dest, s_fresh.tunes.size,
                                       s_fresh.tunes.crc)) {
        s_fetching = true;
      }
    } else {
      start_letter();
    }
    return done;
  }
  if (s_state == SYNC_TUNES) {
    char path[CONSOLE_PATH_MAX], fresh[CONSOLE_PATH_MAX];
    FILINFO fi;
    path_of("MUSIC/TUNES.NEW", fresh);
    if (s_tunes && f_stat(fresh, &fi) == FR_OK) { /* only a list that arrived */
      path_of("MUSIC/TUNES.IDX", path);
      f_unlink(path);
      f_rename(fresh, path);
    } else if (s_tunes) {
      fail(now, "the tunes' list");
      return -1;
    }
    /* Last: the catalogue, so an update cut short is done again. */
    path_of("CATALOG.BIN", path);
    path_of("CATALOG.NEW", fresh);
    f_unlink(path);
    f_rename(fresh, path);
    DPRINTF("sync: the catalogue is up to date (serial %lu)\n", (unsigned long)s_fresh.serial);
    s_state = SYNC_DONE;
  }
  return -1;
}

int console_sync_poll(uint32_t now) {
  int changed = step(now);
  if (s_free_known && s_free < s_margin && !s_fetching) {
    if (!remove_oldest()) s_free = s_margin; /* nothing left to remove: stop trying */
  }
  if (s_recency_due || (s_recency.dirty && now - s_saved_at >= SAVE_EVERY_MS)) {
    save_recency(now);
  }
  return changed;
}

bool console_sync_busy(void) {
  return s_state != SYNC_DONE && s_state != SYNC_WAIT;
}
