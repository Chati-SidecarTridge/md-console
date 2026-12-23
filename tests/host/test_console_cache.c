// units: rp/src/console_cache.c
/* The cache's decisions (console_cache.c): the letters a new catalogue
 * needs, the files a changed record invalidates, the order games were last
 * seen in and its file, and the eviction batch. */
#include <string.h>

#include "console_cache.h"
#include "test.h"

static console_recency_t r, back;
static uint8_t file[CONSOLE_RECENCY_FILE_MAX];

int main(void) {
  /* The version check: only the letters whose listing changed, the tunes'
   * list on its own; without an old catalogue, every letter with games. */
  console_catalog_t old, fresh;
  memset(&old, 0, sizeof old);
  for (int i = 0; i < CONSOLE_LETTERS_MAX; i++) {
    old.letter[i] = (console_listing_t){.games = (uint16_t)i, .size = 16u + 128u * i,
                                        .crc = 0x1000u + i};
  }
  old.tunes = (console_listing_t){7, 576, 0xABCD};
  fresh = old;
  bool tunes = true;
  CHECK_EQ(console_cache_letters(&old, &fresh, &tunes), 0u);
  CHECK(!tunes);
  fresh.letter[2].crc ^= 1;              /* B: same size, new contents */
  fresh.letter[20].games++;              /* T: a game more */
  fresh.letter[20].size += 128;
  fresh.tunes.crc = 0xBEEF;
  CHECK_EQ(console_cache_letters(&old, &fresh, &tunes), (1u << 2) | (1u << 20));
  CHECK(tunes);
  CHECK_EQ(console_cache_letters(NULL, &fresh, &tunes), 0x07FFFFFEu); /* '0' has none */
  CHECK(tunes);

  /* A changed record: the files whose checksum changed, one gone, one new,
   * the disk set's file; never the tile, whose page is asked by place. */
  console_brief_t a = {1, 10, 20, {0x11, 0x22, 0x33, 0, 0x55}, 0x66};
  console_brief_t b = a;
  CHECK_EQ(console_cache_drops(&a, &b), 0u);
  b.crc[CONSOLE_CRC_PLY] = 0x99;
  b.crc[CONSOLE_CRC_TXT] = 0x44;
  b.crc[CONSOLE_CRC_TIL] = 0x34;
  b.crc[CONSOLE_CRC_MNU] = 0;
  CHECK_EQ(console_cache_drops(&a, &b), (1u << CONSOLE_CRC_PLY) | (1u << CONSOLE_CRC_TXT) |
                                            (1u << CONSOLE_CRC_MNU));
  b = a;
  b.set_crc++;
  CHECK_EQ(console_cache_drops(&a, &b), 1u << CONSOLE_DROP_SET);
  b = a;
  b.menu++;
  CHECK_EQ(console_cache_drops(&a, &b), 1u << CONSOLE_CRC_MNU);
  /* New to the letter: all it has, since another letter may have had it. */
  CHECK_EQ(console_cache_drops(NULL, &a), (1u << CONSOLE_CRC_PIC) | (1u << CONSOLE_CRC_PLY) |
                                              (1u << CONSOLE_CRC_MNU) | (1u << CONSOLE_DROP_SET));

  /* A tile's place: the same game with the same page, or stale. */
  console_brief_t olds[2] = {a, a};
  olds[1].id = 2;
  CHECK(!console_cache_tile_stale(olds, 2, 0, &a));
  CHECK(console_cache_tile_stale(olds, 2, 1, &a)); /* another game there */
  CHECK(console_cache_tile_stale(olds, 2, 2, &a)); /* a place it did not have */
  b = a;
  b.crc[CONSOLE_CRC_TIL]++;
  CHECK(console_cache_tile_stale(olds, 2, 0, &b));

  /* Recency: a look moves a game to the newest; an unknown game is the
   * oldest of all. */
  console_recency_init(&r);
  console_recency_touch(&r, 100);
  console_recency_touch(&r, 200);
  console_recency_touch(&r, 300);
  console_recency_touch(&r, 100);
  CHECK(console_recency_stamp(&r, 100) > console_recency_stamp(&r, 300));
  CHECK(console_recency_stamp(&r, 300) > console_recency_stamp(&r, 200));
  CHECK_EQ(console_recency_stamp(&r, 999), 0);
  CHECK(r.dirty);

  /* The newest n: 100, 300, 200 from the newest. */
  CHECK_EQ(console_recency_newest(&r, 1), console_recency_stamp(&r, 100));
  CHECK_EQ(console_recency_newest(&r, 2), console_recency_stamp(&r, 300));
  CHECK_EQ(console_recency_newest(&r, 8), console_recency_stamp(&r, 200));
  console_recency_init(&back);
  CHECK_EQ(console_recency_newest(&back, 8), 1); /* an unknown file's 0 is never in it */

  /* Full: the oldest game not pinned makes room; a pinned one never does. */
  console_recency_init(&r);
  console_recency_pin(&r, 1); /* the oldest, but played */
  for (uint32_t id = 2; id <= CONSOLE_RECENCY_MAX; id++) console_recency_touch(&r, id);
  CHECK_EQ(r.count, CONSOLE_RECENCY_MAX);
  console_recency_touch(&r, 5000);
  CHECK(console_recency_pinned(&r, 1));
  CHECK(console_recency_stamp(&r, 1) > 0);
  CHECK_EQ(console_recency_stamp(&r, 2), 0); /* the oldest unpinned went */
  CHECK(console_recency_stamp(&r, 5000) > console_recency_stamp(&r, 3));

  /* The clock never wraps: before it would, the stamps are renumbered and
   * keep their order. */
  console_recency_init(&r);
  console_recency_touch(&r, 10);
  console_recency_touch(&r, 20);
  r.clock = UINT16_MAX;
  r.stamp[0] = UINT16_MAX - 1;
  r.stamp[1] = UINT16_MAX;
  console_recency_touch(&r, 30);
  CHECK(console_recency_stamp(&r, 10) < console_recency_stamp(&r, 20));
  CHECK(console_recency_stamp(&r, 20) < console_recency_stamp(&r, 30));
  CHECK(r.clock < 100);

  /* The file: saved and loaded back, the same order and pins. */
  console_recency_init(&r);
  console_recency_touch(&r, 0xAABBCCDD);
  console_recency_pin(&r, 0x11223344);
  console_recency_touch(&r, 0x55667788);
  unsigned len = console_recency_save(&r, file);
  CHECK_EQ(len, 8u + 3u * 8u);
  CHECK(console_recency_load(&back, file, len));
  CHECK_EQ(back.count, 3);
  CHECK_EQ(console_recency_stamp(&back, 0x55667788), console_recency_stamp(&r, 0x55667788));
  CHECK(console_recency_pinned(&back, 0x11223344));
  CHECK(!console_recency_pinned(&back, 0xAABBCCDD));
  console_recency_touch(&back, 0xAABBCCDD); /* the clock carries on */
  CHECK(console_recency_stamp(&back, 0xAABBCCDD) > console_recency_stamp(&back, 0x55667788));
  file[0] = 'X';
  CHECK(!console_recency_load(&back, file, len));
  CHECK_EQ(back.count, 0);

  /* Eviction: the oldest offered, oldest first, a full batch keeping only the
   * oldest. */
  console_evict_t e;
  console_evict_init(&e);
  console_evict_offer(&e, 1, 50, "PIC");
  console_evict_offer(&e, 2, 10, "TIL");
  console_evict_offer(&e, 3, 30, "SET");
  CHECK_EQ(e.count, 3);
  CHECK_EQ(e.id[0], 2u);
  CHECK_EQ(e.id[1], 3u);
  CHECK_EQ(e.id[2], 1u);
  CHECK(strcmp(e.kind[0], "TIL") == 0);
  for (uint32_t id = 100; id < 100 + 2 * CONSOLE_EVICT_BATCH; id++) {
    console_evict_offer(&e, id, (uint16_t)(1000 + id), "PIC");
  }
  CHECK_EQ(e.count, CONSOLE_EVICT_BATCH);
  CHECK_EQ(e.id[0], 2u); /* the oldest stay */
  console_evict_offer(&e, 7, 0, "TXT"); /* never seen: older than all */
  CHECK_EQ(e.id[0], 7u);
  CHECK_EQ(e.count, CONSOLE_EVICT_BATCH);
  for (int i = 1; i < e.count; i++) CHECK(e.stamp[i - 1] <= e.stamp[i]);

  TEST_END();
}
