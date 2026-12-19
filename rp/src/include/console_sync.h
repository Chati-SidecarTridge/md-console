/**
 * File: console_sync.h
 * Description: md-console's cache in the card's console folder, kept in step
 *              with the host (docs/content-layout.md): at start, once the
 *              network is up, the catalogue; the letter indexes and the
 *              tunes' list it says changed (each checked by its size and
 *              CRC-32), the game files a changed record invalidates deleted,
 *              CATALOG.BIN replaced last; the order games were seen in, kept
 *              in RECENT.BIN; and the oldest files removed when the card has
 *              less than the CACHEFREE setting's megabytes free. Polled from
 *              the menu's frame; it shares console_net's one download.
 */
#ifndef CONSOLE_SYNC_H
#define CONSOLE_SYNC_H

#include <stdbool.h>
#include <stdint.h>

/* Loads RECENT.BIN and reads the margin. Call once, after the card. */
void console_sync_init(void);

/* One pass: the catalogue's next step, a removal batch when the card runs
 * short, RECENT.BIN written when due. Returns the letter (0 '0', 1..26
 * 'A'..'Z') whose index was just replaced, -1 when none. */
int console_sync_poll(uint32_t now_ms);

/* True while the catalogue is being brought up to date (the download is
 * its own). */
bool console_sync_busy(void);

/* A game seen (its hero shown, its preview opened); `save` writes
 * RECENT.BIN now rather than at the next due time. */
void console_sync_seen(uint32_t id, bool save);

/* A game played: its disks are never removed. */
void console_sync_played(uint32_t id);

/* Bytes written to the card by a download, for the free-space count. */
void console_sync_wrote(uint32_t bytes);

#endif /* CONSOLE_SYNC_H */
