/**
 * File: console_launch.c
 * Description: starting a game; see console_launch.h.
 */
#include "console_launch.h"

#include "aconfig.h"
#include "cart_shared.h"
#include "commemul.h"
#include "console_content.h"
#include "console_floppy.h"
#include "constants.h"
#include "debug.h"
#include "ff.h"
#include "hardware/watchdog.h"
#include "memfunc.h"
#include "pico/stdlib.h"
#include "reset.h"
#include "romemul.h"
#include "sdcard.h"
#include "settings.h"
#include "target_launch.h" /* the launch image; included here only */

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

/* The disk set's disks in drive A's slots, in the set's order (the one the
 * game boots from first): the Drives Emulator's settings, set in RAM and
 * never saved. A disk the game writes to plays from its .rw copy when there
 * is one (floppy.c writes only to images named so); otherwise read-only. */
static bool launch_disks(const console_launch_t *launch) {
  static const char *const slot[] = {
      ACONFIG_PARAM_DRIVES_FLOPPY_DRIVE_A,   ACONFIG_PARAM_DRIVES_FLOPPY_DRIVE_A_2,
      ACONFIG_PARAM_DRIVES_FLOPPY_DRIVE_A_3, ACONFIG_PARAM_DRIVES_FLOPPY_DRIVE_A_4,
      ACONFIG_PARAM_DRIVES_FLOPPY_DRIVE_A_5, ACONFIG_PARAM_DRIVES_FLOPPY_DRIVE_A_6,
      ACONFIG_PARAM_DRIVES_FLOPPY_DRIVE_A_7, ACONFIG_PARAM_DRIVES_FLOPPY_DRIVE_A_8,
      ACONFIG_PARAM_DRIVES_FLOPPY_DRIVE_A_9};
  console_set_t set;
  if (!console_set_load(launch->set_id, &set)) {
    DPRINTF("launch: disk set %08lX not on the card\n", (unsigned long)launch->set_id);
    return false;
  }
  SettingsContext *ctx = aconfig_getContext();
  for (int i = 0; i < set.disks; i++) {
    char ext[8], path[CONSOLE_PATH_MAX], rw[CONSOLE_PATH_MAX + 4];
    snprintf(ext, sizeof ext, "D%02d", i + 1);
    console_item_path("DISK", launch->set_id, ext, path);
    snprintf(rw, sizeof rw, "%s.rw", path);
    FILINFO fi;
    const char *use = set.disk[i].writes && f_stat(rw, &fi) == FR_OK ? rw : path;
    settings_put_string(ctx, slot[i], use);
    DPRINTF("launch: drive A slot %d: %s (%s)\n", i + 1, use,
            set.disk[i].label);
  }
  return true;
}

void console_launch_run(const console_launch_t *launch) {
  /* As emul_start(): the window cleared, then the image; the bus; the
   * capture ring the floppy's commands arrive through. */
  COPY_FIRMWARE_TO_RAM((uint16_t *)target_launch, target_launch_length);
  if (init_romemul(false) < 0) panic("init_romemul failed");
  if (commemul_init() < 0) panic("commemul_init failed");

  static FATFS fsys;
  SettingsConfigEntry *folder =
      settings_find_entry(aconfig_getContext(), ACONFIG_PARAM_FOLDER);
  const char *folderName = folder ? folder->value : "/console";
  if (sdcard_initFilesystem(&fsys, folderName) != SDCARD_INIT_OK) {
    DPRINTF("launch: no SD card\n");
  }
  console_content_init(folderName);
  if (!launch_disks(launch)) {
    /* Nothing to boot: the floppy stays off and the ST boots without it. */
    settings_put_string(aconfig_getContext(), ACONFIG_PARAM_DRIVES_FLOPPY_ENABLED,
                        "false");
  }
  console_floppy_run(); /* does not return */
}
