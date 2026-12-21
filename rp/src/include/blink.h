/**
 * File: blink.h
 * Description: the floppy's activity LED while a launched game runs: the
 *              green LED, on the Wi-Fi chip of the Pico W, on at the start of
 *              a burst of the floppy's commands (chandler.c pulses after each
 *              answer) and off once they stop, as the Drives Emulator shows
 *              its own; after SELECT changes the disk in drive A, it blinks
 *              that disk's number, as the Drives Emulator does. The chip is
 *              started for the LED alone (no network).
 */
#ifndef BLINK_H
#define BLINK_H

#include <stdbool.h>
#include <stdint.h>

/* Off this long after the last command: a burst shows as one light. */
#define BLINK_ACTIVITY_ON_US 25000u
/* A count's blinks, as the Drives Emulator's. */
#define BLINK_SEQUENCE_ON_MS 200u
#define BLINK_SEQUENCE_OFF_MS 200u

/* The Wi-Fi chip started for the LED (network_initChipOnly()); false when it
 * would not start, and the LED then stays dark. Once, from a launch. */
bool blink_init(void);

/* A command answered: the LED on, written only at a burst's start (on a Pico
 * W each write is a bus transaction to the Wi-Fi chip, about 200 us). */
void blink_activityPulse(void);

/* From the floppy's loop: the LED off once the burst is over, and a count's
 * blinks timed. */
void blink_poll(void);

/* `count` blinks (a disk's number in its set); the floppy's activity does
 * not light the LED until they are over. */
void blink_startCountSequence(uint8_t count);

extern volatile uint32_t blinkLedToggles; /* over SWD */

#endif /* BLINK_H */
