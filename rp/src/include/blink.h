/**
 * File: blink.h
 * Description: the floppy's activity LED while a launched game runs: the
 *              green LED, on the Wi-Fi chip of the Pico W, on at the start of
 *              a burst of the floppy's commands (chandler.c pulses after each
 *              answer) and off once they stop, as the Drives Emulator shows
 *              its own. The chip is started for the LED alone (no network).
 */
#ifndef BLINK_H
#define BLINK_H

#include <stdbool.h>
#include <stdint.h>

/* Off this long after the last command: a burst shows as one light. */
#define BLINK_ACTIVITY_ON_US 25000u

/* The Wi-Fi chip started for the LED (network_initChipOnly()); false when it
 * would not start, and the LED then stays dark. Once, from a launch. */
bool blink_init(void);

/* A command answered: the LED on, written only at a burst's start (on a Pico
 * W each write is a bus transaction to the Wi-Fi chip, about 200 us). */
void blink_activityPulse(void);

/* From the floppy's loop: the LED off once the burst is over. */
void blink_poll(void);

extern volatile uint32_t blinkLedToggles; /* over SWD */

#endif /* BLINK_H */
