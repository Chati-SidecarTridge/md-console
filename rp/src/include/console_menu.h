/**
 * File: console_menu.h
 * Description: md-console's menu, driven from emul.c's main loop: the
 *              controls once a frame (console_input.h), then a frame drawn
 *              into the chunky buffer and published.
 */
#ifndef CONSOLE_MENU_H
#define CONSOLE_MENU_H

/* Once, after fb_init() and audio_init(): the input mode (the keyboard and
 * both joystick ports) and the menu's first state. */
void console_menu_init(void);

/* The ST rebooted (st_session_consume_boot()): its IKBD was reset, so the
 * input mode goes out again, and the menu starts over. */
void console_menu_restart(void);

/* One pass of the main loop: read the controls, act, draw, publish. */
void console_menu_frame(void);

#endif /* CONSOLE_MENU_H */
