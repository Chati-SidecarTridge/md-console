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

/* SELECT during a game (select.c's callback, or EmuMD's stand-in): the
 * set's next disk in drive A (wrapping). The way back to md-console is the
 * ST's reset: the launch image asks the RP at each boot after the first and
 * the RP restarts into the menu (console_launch.h). True while a launch
 * runs. */
void console_floppy_select(void);

/* The set's order in drive A's slots: slot 1 holds the set's disk `first`
 * (1-based) and the rest follow, wrapping, so a SELECT can blink the set's
 * number of the disk it puts in (blink.h). From the launch, before the run. */
void console_floppy_set_disks(int first, int disks);
bool console_floppy_active(void);

#endif /* CONSOLE_FLOPPY_H */
