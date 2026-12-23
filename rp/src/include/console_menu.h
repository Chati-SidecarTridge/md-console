/**
 * File: console_menu.h
 * Description: md-console's menu, driven from emul.c's main loop: the
 *              controls once a frame (console_input.h), then a frame drawn
 *              into the chunky buffer and published.
 */
#ifndef CONSOLE_MENU_H
#define CONSOLE_MENU_H

#include <stdbool.h>
#include <stdint.h>

/* Once, after fb_init() and audio_init(): the input mode (the keyboard and
 * both joystick ports) and the menu's first state. `card`: the SD card
 * mounted (without one the menu says so). */
void console_menu_init(bool card);

/* The ST rebooted (st_session_consume_boot()): its IKBD was reset, so the
 * input mode goes out again, and the menu starts over. */
void console_menu_restart(void);

/* The power-on intro (console_intro.h): armed once, after
 * console_menu_init(); it plays from the ST's next hello, about 5 s, the
 * catalogue's downloads going on meanwhile. Any key or fire skips it. */
void console_menu_intro(void);

/* One pass of the main loop: read the controls, act, draw, publish. */
void console_menu_frame(void);

/* Every file the menu may be writing closed (a download, a disk's copy, the
 * search's list): before the RP restarts, whatever the reason. */
void console_menu_close_files(void);

/* Where the main loop's time goes, in microseconds summed since boot, in
 * every build: read over SWD without stopping the RP (tools/dev/swd.py
 * frames). emul.c times the loop's calls; the menu times its parts. */
typedef struct {
  uint32_t passes;    /* main loop passes */
  uint32_t loopUs;    /* the passes, whole */
  uint32_t menuUs;    /* console_menu_frame() */
  uint32_t wantsUs;   /* in it: what to fetch (the plan ahead, the walk) */
  uint32_t walkUs;    /* in that: the background walk */
  uint32_t syncUs;    /* in it: the cache's poll (lists, arrivals) */
  uint32_t publishUs; /* in it: fb_publish(), the wait for the ST included */
  uint32_t netUs;     /* console_net_poll(): lwIP, a download's writes */
  uint32_t soundUs;   /* console_sound_poll() and audio_render_frame() */
  uint32_t longestUs; /* the longest pass */
  uint32_t aheadUs;   /* in wants: the plan ahead's records */
  uint32_t searchUs;  /* in wants: the search index's build */
  uint32_t listUs;    /* in wants: the list itself (the walk included) */
  uint32_t slow[5];   /* passes over 20, 40, 60, 100 and 200 ms */
} console_frame_times_t;
extern volatile console_frame_times_t consoleFrameTimes;

#endif /* CONSOLE_MENU_H */
