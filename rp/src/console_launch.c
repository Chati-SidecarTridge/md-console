/**
 * File: console_launch.c
 * Description: starting a game; see console_launch.h.
 */
#include "console_launch.h"

#include "cart_shared.h"
#include "constants.h"
#include "debug.h"
#include "hardware/watchdog.h"
#include "pico/stdlib.h"
#include "reset.h"

/* Scratch words 0..3: the SDK's watchdog_reboot() uses 4..7. */
#define LAUNCH_MAGIC 0x4C4E4348u /* "LNCH" */

void console_launch_go(const console_launch_t *launch) {
  DPRINTF("launch: game %08lX, disk set %08lX\n", (unsigned long)launch->game_id,
          (unsigned long)launch->set_id);
  watchdog_hw->scratch[0] = LAUNCH_MAGIC;
  watchdog_hw->scratch[1] = launch->game_id;
  watchdog_hw->scratch[2] = launch->set_id;
  watchdog_hw->scratch[3] = (uint32_t)(uint8_t)launch->letter;
  /* As st_session_return_to_booster(): the ST sees CMD_RESET within a VBL,
   * waits a couple of seconds in its own RAM and cold-resets, by when the
   * RP serves the floppy image. */
  *((volatile uint32_t *)((uintptr_t)&__rom_in_ram_start__ +
                          CART_CMD_SENTINEL_OFFSET)) =
      cart_asM68kLong(CART_CMD_RESET);
  sleep_ms(100); /* several VBLs: the ST must see it before the bus goes */
  reset_device();
}

bool console_launch_take(console_launch_t *out) {
  if (watchdog_hw->scratch[0] != LAUNCH_MAGIC) return false;
  out->game_id = watchdog_hw->scratch[1];
  out->set_id = watchdog_hw->scratch[2];
  out->letter = (char)watchdog_hw->scratch[3];
  watchdog_hw->scratch[0] = 0;
  return true;
}
