/**
 * File: console_floppy.h
 * Description: the Drives Emulator's floppy (floppy.c, chandler.c, copied
 *              from md-drives-emulator v1.2.2) run during a launch. Apart
 *              from console_launch.c, since its memfunc macros are not
 *              md-console's.
 */
#ifndef CONSOLE_FLOPPY_H
#define CONSOLE_FLOPPY_H

/* After the launch image is served and drive A's settings are set: the
 * command handler and the floppy, then their loop, as the Drives Emulator
 * runs them. Does not return. */
void console_floppy_run(void);

#endif /* CONSOLE_FLOPPY_H */
