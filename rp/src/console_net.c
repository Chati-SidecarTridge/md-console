/**
 * File: console_net.c
 * Description: md-console's network (console_net.h): the Wi-Fi join as a
 *              state machine checked on every pass of the main loop, lwIP
 *              polled from there (pico_cyw43_arch_lwip_poll), and downloads
 *              through download.c, whose body goes to the card one chunk
 *              per pass.
 */
#include "console_net.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aconfig.h"
#include "debug.h"
#include "download.h"
#include "fb.h"
#include "ff.h"
#include "gconfig.h"
#include "network.h"
#include "console_sync.h"
#include "pico/stdlib.h"

/* A join gets this long to reach an address, and is started again this many
 * times after a failure that may pass (no answer, no such network yet); a
 * wrong password is final. */
#define JOIN_TIMEOUT_MS 30000u
#define JOIN_ATTEMPTS 3
/* While up, the link is looked at once a second. */
#define LINK_CHECK_MS 1000u
/* The card writes a download may take in one pass of the main loop, after
 * the frame is published: a guess that leaves the next frame its drawing
 * time (a 4 KB write blocked about 16 ms on the device), to be measured at
 * the release gate. At least one piece of two sectors goes each pass. */
/* The card writes a pass may spend on a download's body. After a frame
 * that was on time (the publish waited for the ST), whatever is left before
 * the acknowledgement 40 ms after the last one, once the pass's own work
 * (estimated, console_net_frame_work()) and a margin are kept for it: while
 * a download writes, the menu may drop to 25 frames a second, never lower,
 * and the downloads keep most of their speed. After a late frame, a fixed
 * budget. */
#define WRITE_BUDGET_US 5000u
#define WRITE_FRAME_US 40000u /* the menu's floor while writing: 25 fps */
#define FRAME_MARGIN_US 2000u  /* the transpose's spread, interrupts */
#define ON_TIME_WAIT_US 200u   /* a publish that waited this long was on time */
static uint32_t s_work_us = 10000u; /* the pass's own work: rises at once, falls back
                                       a quarter of the way a pass, so one slow pass
                                       holds the writes back only a few frames */

static console_net_state_t s_state = CONSOLE_NET_OFF;
static const char *s_status = "No Wi-Fi set up";
static int s_attempt;
static absolute_time_t s_deadline;
static absolute_time_t s_next_check;
static char s_ssid[MAX_SSID_LENGTH];
static char s_host[DOWNLOAD_BUFFLINE_SIZE];

static console_fetch_t s_fetch = CONSOLE_FETCH_IDLE;
static char s_url[DOWNLOAD_URL_SIZE];
static char s_dest[DOWNLOAD_BUFFLINE_SIZE];

static void set_state(console_net_state_t state, const char *status) {
  s_state = state;
  s_status = status;
}

static bool start_join(void) {
  s_attempt++;
  int err = network_wifiStaConnect();
  if (err != NETWORK_WIFI_STA_CONN_OK) {
    DPRINTF("net: cannot start joining %s (%d)\n", s_ssid, err);
    set_state(CONSOLE_NET_FAILED, "Wi-Fi did not start");
    return false;
  }
  DPRINTF("net: joining %s (attempt %d)\n", s_ssid, s_attempt);
  set_state(CONSOLE_NET_JOINING, "Joining Wi-Fi");
  s_deadline = make_timeout_time_ms(JOIN_TIMEOUT_MS);
  return true;
}

/* While the frame waits for the ST's acknowledgement (most of a frame, at
 * times), lwIP and the Wi-Fi chip are polled too, every half millisecond,
 * so a connection's answer, a response or a window does not wait for the
 * next pass of the main loop. Nothing here touches the card: the body is
 * queued, and written after the frame (download.c). */
#define WAIT_POLL_US 500u

static void wait_poll(void) {
  static uint32_t last;
  uint32_t now = time_us_32();
  if (now - last < WAIT_POLL_US) return;
  last = now;
  network_safePoll();
}

void console_net_init(void) {
  SettingsConfigEntry *host =
      settings_find_entry(aconfig_getContext(), ACONFIG_PARAM_HOST);
  snprintf(s_host, sizeof s_host, "%s", host ? host->value : "");
  /* A trailing slash would double the one each path starts after. */
  size_t n = strlen(s_host);
  while (n > 0 && s_host[n - 1] == '/') s_host[--n] = '\0';

  SettingsConfigEntry *mode =
      settings_find_entry(gconfig_getContext(), PARAM_WIFI_MODE);
  SettingsConfigEntry *ssid =
      settings_find_entry(gconfig_getContext(), PARAM_WIFI_SSID);
  snprintf(s_ssid, sizeof s_ssid, "%s", ssid ? ssid->value : "");
  int wifi_mode = mode ? atoi(mode->value) : WIFI_MODE_AP;
#ifdef EMUMD
  /* EmuMD's stand-in for Booster's first run names a network ("EmuMD") but
   * leaves the mode at its default, 0; Booster stores station (1) when it
   * saves a network. */
  if (s_ssid[0] != '\0') wifi_mode = WIFI_MODE_STA;
#endif
  if (wifi_mode != WIFI_MODE_STA || s_ssid[0] == '\0') {
    DPRINTF("net: no Wi-Fi set up\n");
    set_state(CONSOLE_NET_OFF, "No Wi-Fi set up");
    return;
  }
  if (network_wifiInit(WIFI_MODE_STA) != 0) {
    DPRINTF("net: the Wi-Fi chip did not start\n");
    set_state(CONSOLE_NET_FAILED, "Wi-Fi did not start");
    return;
  }
  DPRINTF("net: host %s\n", s_host[0] ? s_host : "(none)");
  fb_set_wait_hook(wait_poll);
  s_attempt = 0;
  start_join();
}

/* The join, looked at on every pass until it ends. */
static void poll_join(void) {
  wifi_sta_conn_status_t status = network_wifiConnStatus(NULL, 0);
  if (status == CONNECTED_WIFI_IP) {
    ip_addr_t ip = network_getCurrentIp();
    DPRINTF("net: up, %s\n", ipaddr_ntoa(&ip));
    set_state(CONSOLE_NET_UP, NULL);
    s_next_check = make_timeout_time_ms(LINK_CHECK_MS);
    return;
  }
  const char *why = NULL;
  bool final = false;
  if (status == BADAUTH_ERROR) {
    why = "Wi-Fi: wrong password";
    final = true;
  } else if (status == CONNECT_FAILED_ERROR) {
    why = "Wi-Fi: network not found";
  } else if (status == GENERIC_ERROR) {
    why = "Wi-Fi: the join failed";
  } else if (absolute_time_diff_us(get_absolute_time(), s_deadline) <= 0) {
    why = "Wi-Fi: no answer";
  }
  if (why == NULL) return; /* still joining */
  DPRINTF("net: %s, %s\n", s_ssid, why);
  if (!final && s_attempt < JOIN_ATTEMPTS) {
    start_join();
    return;
  }
  set_state(CONSOLE_NET_FAILED, why);
}

/* While up: the link, once a second. A link lost is joined again. */
static void poll_link(void) {
  if (absolute_time_diff_us(get_absolute_time(), s_next_check) > 0) return;
  s_next_check = make_timeout_time_ms(LINK_CHECK_MS);
  if (network_wifiConnStatus(NULL, 0) == CONNECTED_WIFI_IP) return;
  DPRINTF("net: the link to %s was lost\n", s_ssid);
  s_attempt = 0;
  start_join();
}

/* The folders above `path`, made when missing (a shard folder the card has
 * not needed before). */
static void make_parents(const char *path) {
  char dir[DOWNLOAD_BUFFLINE_SIZE];
  snprintf(dir, sizeof dir, "%s", path);
  for (char *p = dir + 1; *p; p++) {
    if (*p != '/') continue;
    *p = '\0';
    FRESULT r = f_mkdir(dir);
    if (r != FR_OK && r != FR_EXIST) DPRINTF("net: cannot make %s (%d)\n", dir, r);
    *p = '/';
  }
}

volatile console_net_times_t consoleNetTimes;
static uint32_t s_started_us; /* this file's start: console_net_fetch called */
static uint32_t s_sent_us;    /* its request sent: console_net_fetch returned */
static uint32_t s_ended_us;   /* the last file's end, 0 before the first */
static uint32_t s_checks_at;  /* consoleNetTimes.checks at the last file's end */
static uint32_t s_gap_us;     /* from it to this file's start, 0 if longer than 1 s */

/* The ready file renamed into place: an older one there goes first, only
 * when there is one; its folders are made only when the rename finds none. */
static bool rename_into_place(const char *tmp, const char *dest) {
  FRESULT res = f_rename(tmp, dest);
  if (res == FR_NO_PATH) {
    make_parents(dest); /* a shard folder the card has not needed before */
    res = f_rename(tmp, dest);
  }
  if (res == FR_EXIST) {
    f_unlink(dest);
    res = f_rename(tmp, dest);
  }
  if (res != FR_OK) {
    DPRINTF("net: cannot rename %s to %s (%d)\n", tmp, dest, res);
    f_unlink(tmp);
  }
  return res == FR_OK;
}

/* A file whole and checked, waiting for its rename (console_net_complete()),
 * and what its log line and timers need then: on the heap while it waits,
 * since the debug build has no static room for its two paths. */
typedef struct {
  char tmp[DOWNLOAD_BUFFLINE_SIZE], dest[DOWNLOAD_BUFFLINE_SIZE];
  download_stats_t st;
  uint32_t started, sent, seen, closed, gap;
} ready_t;
static ready_t *s_ready;

static void poll_fetch(void) {
  download_poll_t r = download_poll();
  if (r == DOWNLOAD_POLL_CONTINUE) return;
  uint32_t seen = time_us_32();
  download_err_t err = download_finish();
  uint32_t closed = time_us_32();
  s_ended_us = seen ? seen : 1u; /* the next request may go out from here */
  if (r != DOWNLOAD_POLL_COMPLETED || err != DOWNLOAD_OK) {
    DPRINTF("net: fetch failed, %s (error %d, HTTP %d)\n", s_url, err,
            download_getHttpStatus());
    s_fetch = CONSOLE_FETCH_FAILED;
    return;
  }
  ready_t *rd = malloc(sizeof *rd);
  if (rd == NULL) { /* no room to wait: renamed at once, as before */
    char tmp[DOWNLOAD_BUFFLINE_SIZE];
    download_getTmpPath(tmp);
    if (!rename_into_place(tmp, s_dest)) {
      s_fetch = CONSOLE_FETCH_FAILED;
      return;
    }
    download_stats_t st;
    download_getStats(&st);
    DPRINTF("net: fetched %s, %lu bytes\n", s_dest, (unsigned long)st.bytes);
    console_sync_wrote(st.bytes); /* the free space counted, timers left out */
    s_fetch = CONSOLE_FETCH_DONE;
    return;
  }
  download_getTmpPath(rd->tmp);
  snprintf(rd->dest, sizeof rd->dest, "%s", s_dest);
  download_getStats(&rd->st);
  rd->started = s_started_us;
  rd->sent = s_sent_us;
  rd->seen = seen;
  rd->closed = closed;
  rd->gap = s_gap_us;
  s_ready = rd;
  s_fetch = CONSOLE_FETCH_READY;
}

console_fetch_t console_net_complete(void) {
  if (s_ready == NULL) return CONSOLE_FETCH_IDLE;
  ready_t *rd = s_ready;
  s_ready = NULL;
  if (s_fetch == CONSOLE_FETCH_READY) s_fetch = CONSOLE_FETCH_IDLE;
  bool ok = rename_into_place(rd->tmp, rd->dest);
  uint32_t renamed = time_us_32();
  if (!ok) {
    free(rd);
    return CONSOLE_FETCH_FAILED;
  }
  const download_stats_t *st = &rd->st;
  /* A redirect's hop leaves the headers of the last one: the request sent
   * stands for the first hop's. */
  uint32_t headers = st->headersAt ? st->headersAt : rd->sent;
  uint32_t done = st->doneAt ? st->doneAt : rd->seen;
  volatile console_net_times_t *t = &consoleNetTimes;
  t->files++;
  t->startUs += rd->sent - rd->started;
  t->headersUs += headers - rd->sent;
  t->bodyUs += done - headers;
  t->seenUs += rd->seen - done;
  t->closeUs += rd->closed - rd->seen;
  t->renameUs += renamed - rd->closed; /* the next request's start included */
  t->bytes += st->bytes;
  DPRINTF("net: fetched %s, %lu bytes\n", rd->dest, (unsigned long)st->bytes);
  console_sync_wrote(st->bytes);
  uint32_t took = renamed - rd->started;
  DPRINTF("net: %lu us, %lu KB/s, start %lu, headers %lu, body %lu, seen %lu, "
          "close %lu, rename %lu, gap %lu; %lu writes, %lu us, longest %lu us; "
          "%lu card checks\n",
          (unsigned long)took,
          took >= 1000u ? (unsigned long)(st->bytes / (took / 1000u)) : 0ul,
          (unsigned long)(rd->sent - rd->started),
          (unsigned long)(headers - rd->sent), (unsigned long)(done - headers),
          (unsigned long)(rd->seen - done), (unsigned long)(rd->closed - rd->seen),
          (unsigned long)(renamed - rd->closed), (unsigned long)rd->gap,
          (unsigned long)st->writes, (unsigned long)st->writeUs,
          (unsigned long)st->longestWriteUs,
          (unsigned long)(t->checks - s_checks_at));
  s_checks_at = t->checks;
  free(rd);
  return CONSOLE_FETCH_DONE;
}

/* The green LED, on the Wi-Fi chip, blinks while a file downloads and is
 * off otherwise: toggled by time, so a stalled transfer still blinks, and
 * written over the chip's bus only when it changes. */
#define LED_HALF_PERIOD_US 125000u /* 4 Hz */
static bool s_led;
static uint64_t s_led_from; /* when the download in flight started */
volatile uint32_t consoleNetLedToggles; /* over SWD */

static void update_led(void) {
  bool on = false;
  if (s_fetch == CONSOLE_FETCH_BUSY) {
    if (s_led_from == 0) s_led_from = time_us_64();
    on = ((time_us_64() - s_led_from) / LED_HALF_PERIOD_US) % 2u == 0;
  } else {
    s_led_from = 0;
  }
  if (on == s_led) return;
  s_led = on;
  consoleNetLedToggles++;
#ifdef CYW43_WL_GPIO_LED_PIN
  cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, on);
#endif
}

static uint32_t write_budget(void) {
#ifdef EMUMD
  return WRITE_BUDGET_US; /* EmuMD's clock steps by about 3 ms: no deadline */
#endif
  uint32_t ack, waited;
  fb_publish_timing(&ack, &waited);
  if (waited < ON_TIME_WAIT_US) return WRITE_BUDGET_US;
  int32_t left = (int32_t)(ack + WRITE_FRAME_US - time_us_32()) - (int32_t)s_work_us -
                 (int32_t)FRAME_MARGIN_US;
  return left > 0 ? (uint32_t)left : 0;
}

void console_net_poll(void) {
  if (s_state == CONSOLE_NET_OFF) return;
  network_safePoll();
  if (s_state == CONSOLE_NET_JOINING) poll_join();
  if (s_state == CONSOLE_NET_UP && s_fetch != CONSOLE_FETCH_BUSY) poll_link();
  if (s_fetch == CONSOLE_FETCH_BUSY) {
    download_setWriteBudget(write_budget());
    poll_fetch();
  }
  update_led();
}

void console_net_frame_work(uint32_t us) {
  /* A pass that renamed a file or opened a picture is no measure of the
   * next: a sample counts for one frame at most. */
  if (us > 20000u) us = 20000u;
  s_work_us = us > s_work_us ? us : s_work_us - (s_work_us - us) / 4;
}

console_net_state_t console_net_state(void) { return s_state; }

const char *console_net_status(void) { return s_status; }

bool console_net_fetch(const char *path, const char *dest, uint32_t size,
                       uint32_t crc) {
  if (s_state != CONSOLE_NET_UP || s_host[0] == '\0' ||
      s_fetch == CONSOLE_FETCH_BUSY) {
    return false;
  }
  s_started_us = time_us_32();
  s_gap_us = 0;
  if (s_ended_us != 0 && s_started_us - s_ended_us < 1000000u) {
    s_gap_us = s_started_us - s_ended_us;
    consoleNetTimes.gapUs += s_gap_us;
    consoleNetTimes.gaps++;
  }
  s_ended_us = 0;
  snprintf(s_url, sizeof s_url, "%s/%s", s_host, path);
  snprintf(s_dest, sizeof s_dest, "%s", dest);
  download_setFilepath(s_url);
  download_setDestination(s_dest);
  download_setExpected(size, crc);
  DPRINTF("net: fetching %s\n", s_url);
  if (download_start() != DOWNLOAD_OK) {
    DPRINTF("net: fetch did not start, %s (error %d)\n", s_url,
            download_getError());
    download_finish();
    s_fetch = CONSOLE_FETCH_FAILED;
    return true; /* its failure is reported as a result */
  }
  s_sent_us = time_us_32();
  s_fetch = CONSOLE_FETCH_BUSY;
  return true;
}

uint32_t console_net_bytes(void) {
  if (s_fetch != CONSOLE_FETCH_BUSY) return 0;
  download_stats_t st;
  download_getStats(&st);
  return st.bytes;
}

void console_net_cancel(void) {
  if (s_fetch == CONSOLE_FETCH_BUSY) download_cancel();
}

void console_net_stop(void) {
  console_net_complete(); /* a ready file is whole: under its name before leaving */
  if (s_fetch != CONSOLE_FETCH_BUSY) return;
  download_cancel();
  download_finish(); /* its file closed now: nothing polls after this */
  s_fetch = CONSOLE_FETCH_FAILED;
  DPRINTF("net: download stopped\n");
}

console_fetch_t console_net_fetch_result(void) {
  console_fetch_t r = s_fetch;
  if (r == CONSOLE_FETCH_DONE || r == CONSOLE_FETCH_FAILED) {
    s_fetch = CONSOLE_FETCH_IDLE;
  }
  return r;
}
