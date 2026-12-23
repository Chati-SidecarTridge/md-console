/**
 * File: console_cache.c
 * Description: md-console's cache decisions (console_cache.h). Plain C.
 */
#include "console_cache.h"

#include <string.h>

static bool same_listing(const console_listing_t *a, const console_listing_t *b) {
  return a->games == b->games && a->size == b->size && a->crc == b->crc;
}

uint32_t console_cache_letters(const console_catalog_t *old,
                               const console_catalog_t *fresh, bool *tunes) {
  uint32_t mask = 0;
  for (int i = 0; i < CONSOLE_LETTERS_MAX; i++) {
    bool changed = old ? !same_listing(&old->letter[i], &fresh->letter[i])
                       : fresh->letter[i].games > 0;
    if (changed) mask |= 1u << i;
  }
  *tunes = old ? !same_listing(&old->tunes, &fresh->tunes) : fresh->tunes.games > 0;
  return mask;
}

unsigned console_cache_drops(const console_brief_t *old, const console_brief_t *now) {
  unsigned files = 0;
  for (int i = 0; i < CONSOLE_CRCS; i++) {
    if (old ? old->crc[i] != now->crc[i] : now->crc[i] != 0) files |= 1u << i;
  }
  if (old && old->menu != now->menu) files |= 1u << CONSOLE_CRC_MNU;
  if (old ? old->set != now->set || old->set_crc != now->set_crc : now->set_crc != 0) {
    files |= 1u << CONSOLE_DROP_SET;
  }
  return files & ~(1u << CONSOLE_CRC_TIL);
}

bool console_cache_tile_stale(const console_brief_t *olds, int n_olds, int place,
                              const console_brief_t *now) {
  return place >= n_olds || olds[place].id != now->id ||
         olds[place].crc[CONSOLE_CRC_TIL] != now->crc[CONSOLE_CRC_TIL];
}

void console_recency_init(console_recency_t *r) { memset(r, 0, sizeof *r); }

static int find(const console_recency_t *r, uint32_t id) {
  for (int i = 0; i < r->count; i++) {
    if (r->id[i] == id) return i;
  }
  return -1;
}

/* Before the clock wraps, the stamps become 1..count in their order, so a
 * stamp never repeats and the oldest stays the smallest. */
static void renumber(console_recency_t *r) {
  /* Each game's new stamp is its rank (ties by slot), so any stamps, a new
   * slot's 0 included, keep their order. Rare: once in 65,535 looks. */
  uint16_t rank[CONSOLE_RECENCY_MAX];
  for (int i = 0; i < r->count; i++) {
    uint16_t below = 0;
    for (int k = 0; k < r->count; k++) {
      if (r->stamp[k] < r->stamp[i] || (r->stamp[k] == r->stamp[i] && k < i)) below++;
    }
    rank[i] = below;
  }
  for (int i = 0; i < r->count; i++) r->stamp[i] = (uint16_t)(rank[i] + 1);
  r->clock = r->count;
}

/* The slot for `id`: its own, a free one, or the oldest unpinned game's. -1
 * when every game in a full table is pinned. */
static int slot(console_recency_t *r, uint32_t id) {
  int i = find(r, id);
  if (i >= 0) return i;
  if (r->count < CONSOLE_RECENCY_MAX) {
    i = r->count++;
  } else {
    for (int k = 0; k < r->count; k++) {
      if (!r->pinned[k] && (i < 0 || r->stamp[k] < r->stamp[i])) i = k;
    }
    if (i < 0) return -1;
  }
  r->id[i] = id;
  r->pinned[i] = 0;
  return i;
}

void console_recency_touch(console_recency_t *r, uint32_t id) {
  int i = slot(r, id);
  if (i < 0) return;
  if (r->clock == UINT16_MAX) renumber(r);
  r->stamp[i] = ++r->clock;
  r->dirty = true;
}

void console_recency_pin(console_recency_t *r, uint32_t id) {
  console_recency_touch(r, id);
  int i = find(r, id);
  if (i >= 0) r->pinned[i] = 1;
}

uint16_t console_recency_stamp(const console_recency_t *r, uint32_t id) {
  int i = find(r, id);
  return i < 0 ? 0 : r->stamp[i];
}

bool console_recency_pinned(const console_recency_t *r, uint32_t id) {
  int i = find(r, id);
  return i >= 0 && r->pinned[i];
}

uint16_t console_recency_newest(const console_recency_t *r, int n) {
  uint16_t top[16]; /* newest first */
  int kept = 0;
  if (n > 16) n = 16;
  for (int i = 0; i < r->count; i++) {
    int at = kept;
    while (at > 0 && top[at - 1] < r->stamp[i]) at--;
    if (at >= n) continue;
    if (kept < n) kept++;
    memmove(top + at + 1, top + at, (size_t)(kept - at - 1) * sizeof *top);
    top[at] = r->stamp[i];
  }
  /* Never 0: a file not in the table is not in use. */
  return kept && top[kept - 1] ? top[kept - 1] : 1;
}

static void put16(uint8_t *p, uint16_t v) {
  p[0] = (uint8_t)v;
  p[1] = (uint8_t)(v >> 8);
}
static void put32(uint8_t *p, uint32_t v) {
  put16(p, (uint16_t)v);
  put16(p + 2, (uint16_t)(v >> 16));
}
static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t get32(const uint8_t *p) {
  return get16(p) | (uint32_t)get16(p + 2) << 16;
}

void console_recency_save_header(const console_recency_t *r, uint8_t out[8]) {
  memcpy(out, "MDCR", 4);
  put16(out + 4, 1);
  put16(out + 6, r->count);
}

void console_recency_save_entry(const console_recency_t *r, int i, uint8_t out[8]) {
  put32(out, r->id[i]);
  put16(out + 4, r->stamp[i]);
  out[6] = r->pinned[i];
  out[7] = 0;
}

int console_recency_load_header(console_recency_t *r, const uint8_t in[8]) {
  console_recency_init(r);
  if (memcmp(in, "MDCR", 4) != 0 || get16(in + 4) != 1) return -1;
  uint16_t n = get16(in + 6);
  return n > CONSOLE_RECENCY_MAX ? -1 : n;
}

void console_recency_load_entry(console_recency_t *r, int i, const uint8_t in[8]) {
  r->id[i] = get32(in);
  r->stamp[i] = get16(in + 4);
  r->pinned[i] = in[6] ? 1 : 0;
  if (r->stamp[i] > r->clock) r->clock = r->stamp[i];
  if (i >= r->count) r->count = (uint16_t)(i + 1);
}

unsigned console_recency_save(const console_recency_t *r, uint8_t *out) {
  console_recency_save_header(r, out);
  for (int i = 0; i < r->count; i++) console_recency_save_entry(r, i, out + 8 + 8 * i);
  return 8u + 8u * r->count;
}

bool console_recency_load(console_recency_t *r, const uint8_t *in, unsigned len) {
  int n = len < 8 ? -1 : console_recency_load_header(r, in);
  if (n < 0 || len < 8u + 8u * (unsigned)n) {
    console_recency_init(r);
    return false;
  }
  for (int i = 0; i < n; i++) console_recency_load_entry(r, i, in + 8 + 8 * i);
  return true;
}

void console_evict_init(console_evict_t *e) { memset(e, 0, sizeof *e); }

void console_evict_offer(console_evict_t *e, uint32_t id, uint16_t stamp,
                         const char *kind) {
  int at = e->count;
  if (at == CONSOLE_EVICT_BATCH) {
    if (stamp >= e->stamp[at - 1]) return; /* newer than all kept */
    at--;                                  /* the newest kept goes */
  } else {
    e->count++;
  }
  /* Insertion, oldest first. */
  while (at > 0 && e->stamp[at - 1] > stamp) {
    e->id[at] = e->id[at - 1];
    e->stamp[at] = e->stamp[at - 1];
    memcpy(e->kind[at], e->kind[at - 1], sizeof e->kind[at]);
    at--;
  }
  e->id[at] = id;
  e->stamp[at] = stamp;
  strncpy(e->kind[at], kind, sizeof e->kind[at] - 1);
  e->kind[at][sizeof e->kind[at] - 1] = '\0';
}
