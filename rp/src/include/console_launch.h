/**
 * File: console_launch.h
 * Description: starting a game. Fire on "play" records the game in the
 *              watchdog's scratch words, which survive the RP's restart and
 *              not a power cycle, asks the ST for a cold reset and restarts
 *              the RP; at the next boot emul.c takes the record (once) and
 *              serves the floppy image instead of the menu.
 */
#ifndef CONSOLE_LAUNCH_H
#define CONSOLE_LAUNCH_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
  uint32_t game_id; /* the game's id in its letter's index */
  uint32_t set_id;  /* its disk set, DISK/<xx>/<set>.SET */
  char letter;      /* the letter whose index holds the record */
} console_launch_t;

/* Records the launch, asks the ST for a cold reset and restarts the RP.
 * Does not return. */
void console_launch_go(const console_launch_t *launch);

/* At boot: true, with the record, when the last restart was a launch. The
 * record is cleared, so the restart after it is the menu again. */
bool console_launch_take(console_launch_t *out);

#endif /* CONSOLE_LAUNCH_H */
