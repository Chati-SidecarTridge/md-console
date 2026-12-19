/**
 * File: console_floppy.c
 * Description: the Drives Emulator's floppy during a launch; see
 *              console_floppy.h.
 */
#include "console_floppy.h"

#include "chandler.h"
#include "fb_chunked.h"
#include "floppy.h"

void console_floppy_run(void) {
  /* The command buffers (12.5 KB) in the menu's framebuffer, which nothing
   * draws into during a launch. */
  _Static_assert(CHANDLER_MEMORY_BYTES <= sizeof(fb_chunked_buffer),
                 "the command buffers do not fit the framebuffer");
  chandler_setMemory(fb_chunked_buffer);
  chandler_init();
  floppy_init();
  chandler_addCB(floppy_loop);
  DPRINTF("launch: the floppy is ready\n");
  while (true) {
    chandler_loop();
    floppy_tick();
  }
}
