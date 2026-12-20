/**
 * File: console_net.h
 * Description: md-console's network: joins the Wi-Fi network Booster set up
 *              and fetches files from the content host onto the card, one
 *              at a time, polled from the main loop. Nothing here waits: a
 *              join and a download go on across the loop's passes while the
 *              menu draws its frames and the music plays.
 */
#ifndef CONSOLE_NET_H
#define CONSOLE_NET_H

#include <stdbool.h>

typedef enum {
  CONSOLE_NET_OFF,     /* no Wi-Fi set up (no network name, or AP mode) */
  CONSOLE_NET_JOINING, /* joining, or waiting for an address */
  CONSOLE_NET_UP,      /* joined, with an address */
  CONSOLE_NET_FAILED,  /* the join failed: console_net_status() says why */
} console_net_state_t;

typedef enum {
  CONSOLE_FETCH_IDLE,   /* none asked for, or its result already taken */
  CONSOLE_FETCH_BUSY,   /* on its way */
  CONSOLE_FETCH_DONE,   /* on the card under its destination */
  CONSOLE_FETCH_FAILED, /* not on the card; the destination is untouched */
} console_fetch_t;

/* Reads the global settings' Wi-Fi and the app's host, brings the Wi-Fi chip
 * up and starts the join. Call once, after the card is mounted. */
void console_net_init(void);

/* One pass of the network: lwIP's work, the join's progress, a download's
 * next piece (at most one card write). Call on every pass of the main loop. */
void console_net_poll(void);

console_net_state_t console_net_state(void);

/* A line for the screen while the network is not up ("Joining Wi-Fi", "Wi-Fi:
 * wrong password", ...), or NULL when it is up. */
const char *console_net_status(void);

/* Starts fetching `path` (relative to the host, "console/INDEX/Q.IDX") to
 * `dest` on the card (a full path; missing folders are made). It must arrive
 * with `size` bytes and CRC-32 `crc`, as the published layout lists them, or
 * it fails and the card keeps nothing (size 0: not checked). False if the
 * network is not up, no host is set, or a fetch is already on its way. */
#include <stdint.h>
bool console_net_fetch(const char *path, const char *dest, uint32_t size,
                       uint32_t crc);

/* What the fetch on its way has written to the card so far (0 when none):
 * a progress bar's part of it. */
uint32_t console_net_bytes(void);

/* Stops the fetch on its way; it then reports FAILED, the card keeping
 * nothing of it. */
void console_net_cancel(void);

/* The download in flight stopped at once, its file closed on the card:
 * before the RP restarts. */
void console_net_stop(void);

/* The fetch's state; DONE and FAILED are reported once, then IDLE. */
console_fetch_t console_net_fetch_result(void);

#endif /* CONSOLE_NET_H */
