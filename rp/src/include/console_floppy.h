/**
 * File: console_floppy.h
 * Description: the Drives Emulator's floppy (floppy.c, chandler.c, copied
 *              from md-drives-emulator v1.2.2) run during a launch. Apart
 *              from console_launch.c, since its memfunc macros are not
 *              md-console's.
 */
#ifndef CONSOLE_FLOPPY_H
#define CONSOLE_FLOPPY_H

#include <stdbool.h>

/* After the launch image is served and drive A's settings are set: the
 * command handler and the floppy, then their loop, as the Drives Emulator
 * runs them. Does not return. */
void console_floppy_run(void);

/* SELECT during a game (select.c's callbacks, or EmuMD's stand-in): a tap
 * puts the set's next disk in drive A (wrapping); a hold of 3 s writes what
 * the game wrote and restarts the RP into the menu (the ST, running the
 * game, needs its reset button then). True while a launch runs. */
void console_floppy_select(bool hold);
bool console_floppy_active(void);

#endif /* CONSOLE_FLOPPY_H */
