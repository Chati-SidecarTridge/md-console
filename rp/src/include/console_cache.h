/**
 * File: console_cache.h
 * Description: md-console's cache decisions, apart from the card: which
 *              letter indexes a new catalogue needs, which of a game's files
 *              a changed record invalidates, the order games were last seen
 *              in (kept on the card across power cycles), and the oldest of
 *              the cached files to remove when the card runs short. Plain C,
 *              no SDK and no FatFs (tests/host/test_console_cache.c).
 */
#ifndef CONSOLE_CACHE_H
#define CONSOLE_CACHE_H

#include <stdbool.h>
#include <stdint.h>

#include "console_content.h"

/* The letters (bit i: '0', then 'A'..'Z') whose index a new catalogue needs:
 * those whose listing differs from the old catalogue's, every letter with
 * games when there is no old one (`old` NULL). *tunes says whether the tunes'
 * list changed too. */
uint32_t console_cache_letters(const console_catalog_t *old,
                               const console_catalog_t *fresh, bool *tunes);

/* The files (bit CONSOLE_CRC_*) a game's new record invalidates on the card:
 * every one whose checksum changed, a file the new record no longer has
 * included. */
unsigned console_cache_changed(const uint32_t old_crc[CONSOLE_CRCS],
                               const uint32_t new_crc[CONSOLE_CRCS]);

/* The order games were last seen in: the CONSOLE_RECENCY_MAX most recent,
 * each with a stamp that grows with every look (0: not in the table, older
 * than any), and a pin for a game played (its disks are never removed). */
#define CONSOLE_RECENCY_MAX 512
typedef struct {
  uint32_t id[CONSOLE_RECENCY_MAX];
  uint16_t stamp[CONSOLE_RECENCY_MAX];
  uint8_t pinned[CONSOLE_RECENCY_MAX];
  uint16_t count;
  uint16_t clock; /* the last stamp given */
  bool dirty;     /* changed since it was last saved */
} console_recency_t;

void console_recency_init(console_recency_t *r);
/* A game seen now: the newest stamp; when the table is full the oldest game
 * not pinned makes room. */
void console_recency_touch(console_recency_t *r, uint32_t id);
/* A game played: pinned, and seen now. */
void console_recency_pin(console_recency_t *r, uint32_t id);
uint16_t console_recency_stamp(const console_recency_t *r, uint32_t id);
bool console_recency_pinned(const console_recency_t *r, uint32_t id);

/* The table as a file's bytes ("MDCR", u16 version 1, u16 count, then per
 * game u32 id, u16 stamp, u8 pinned, u8 0) and back. */
#define CONSOLE_RECENCY_FILE_MAX (8u + 8u * CONSOLE_RECENCY_MAX)
unsigned console_recency_save(const console_recency_t *r, uint8_t *out);
bool console_recency_load(console_recency_t *r, const uint8_t *in, unsigned len);
/* The same a piece at a time, for a file read or written through a small
 * buffer: the 8-byte header (its count of entries), then entry i's 8 bytes. */
void console_recency_save_header(const console_recency_t *r, uint8_t out[8]);
void console_recency_save_entry(const console_recency_t *r, int i, uint8_t out[8]);
int console_recency_load_header(console_recency_t *r, const uint8_t in[8]);
void console_recency_load_entry(console_recency_t *r, int i, const uint8_t in[8]);

/* The oldest files offered, while the cached files are walked: the
 * CONSOLE_EVICT_BATCH with the smallest stamps, oldest first. */
#define CONSOLE_EVICT_BATCH 32
typedef struct {
  uint32_t id[CONSOLE_EVICT_BATCH];
  uint16_t stamp[CONSOLE_EVICT_BATCH];
  char kind[CONSOLE_EVICT_BATCH][4]; /* "PIC", "TIL", "SET", ... */
  uint8_t count;
} console_evict_t;

void console_evict_init(console_evict_t *e);
void console_evict_offer(console_evict_t *e, uint32_t id, uint16_t stamp,
                         const char *kind);

#endif /* CONSOLE_CACHE_H */
