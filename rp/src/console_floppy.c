/**
 * File: console_floppy.c
 * Description: the Drives Emulator's floppy during a launch; see
 *              console_floppy.h.
 */
#include "console_floppy.h"

#include "chandler.h"
#include "fb_chunked.h"
#include "floppy.h"
#include "reset.h"
#include "select.h"

static bool s_active;

bool console_floppy_active(void) { return s_active; }

void console_floppy_select(bool hold) {
  if (!s_active) return;
  if (hold) {
    DPRINTF("launch: SELECT held, back to the menu\n");
    floppy_flush(); /* the game's writes on the card before the restart */
    reset_device();
  }
  if (!floppy_canCycleDriveA()) {
    DPRINTF("launch: SELECT, the set has one disk\n");
    return;
  }
  uint8_t slot = 0;
  FRESULT res = floppy_cycleDriveA(&slot);
  DPRINTF("launch: SELECT, drive A to disk %u (FRESULT %d)\n", (unsigned)slot, (int)res);
}

static void select_tap(void) { console_floppy_select(false); }
static void select_hold(void) { console_floppy_select(true); }

void console_floppy_run(void) {
  /* The command buffers (12.5 KB) in the menu's framebuffer, which nothing
   * draws into during a launch. */
  _Static_assert(CHANDLER_MEMORY_BYTES <= sizeof(fb_chunked_buffer),
                 "the command buffers do not fit the framebuffer");
  chandler_setMemory(fb_chunked_buffer);
  chandler_init();
  floppy_init();
  chandler_addCB(floppy_loop);
  select_setResetCallback(select_tap);
  select_setHoldCallback(select_hold);
  s_active = true;
  DPRINTF("launch: the floppy is ready\n");
  while (true) {
    select_poll();
    chandler_loop();
    floppy_tick();
  }
}
