/**
 * File: blink.h
 * Description: the Drives Emulator's activity LED, which floppy.c and
 *              chandler.c (copied from it) pulse on every transfer. The Pico
 *              W's LED is on the Wi-Fi chip, which a launch leaves off, so
 *              here it does nothing.
 */
#ifndef BLINK_H
#define BLINK_H

static inline void blink_activityPulse(void) {}

#endif /* BLINK_H */
