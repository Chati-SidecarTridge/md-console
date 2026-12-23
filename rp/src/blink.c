/**
 * File: blink.c
 * Description: the floppy's activity LED (blink.h), after the Drives
 *              Emulator's blink.c: on at a burst's start, off after
 *              BLINK_ACTIVITY_ON_US without a command.
 */
#include "blink.h"

#include "debug.h"
#include "network.h"
#include "pico/cyw43_arch.h"
#include "pico/stdlib.h"

volatile uint32_t blinkLedToggles;
static bool s_ready;  /* the chip started */
static bool s_on;     /* the LED as last written */
static uint32_t s_last; /* the last command's time */
static uint8_t s_count; /* a count's blinks still to show, 0 when none */
static uint32_t s_next; /* when the count's LED changes next */

static void set_led(bool on) {
  if (!s_ready || on == s_on) return;
  s_on = on;
  blinkLedToggles++;
#ifdef CYW43_WL_GPIO_LED_PIN
  cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, on);
#endif
}

bool blink_init(void) {
#ifdef CYW43_WL_GPIO_LED_PIN
  s_ready = network_initChipOnly() == 0;
#endif
  DPRINTF("launch: activity LED %s\n", s_ready ? "ready" : "not available");
  return s_ready;
}

void blink_activityPulse(void) {
  s_last = time_us_32();
  if (s_count == 0) set_led(true); /* a count is not cut short */
}

void blink_startCountSequence(uint8_t count) {
  if (count == 0) return;
  s_count = count;
  set_led(true);
  s_next = time_us_32() + BLINK_SEQUENCE_ON_MS * 1000u;
}

void blink_poll(void) {
  uint32_t now = time_us_32();
  if (s_count > 0) {
    if ((int32_t)(now - s_next) < 0) return;
    if (s_on) { /* a blink shown: off, and the count down */
      set_led(false);
      if (--s_count == 0) return;
      s_next = now + BLINK_SEQUENCE_OFF_MS * 1000u;
    } else {
      set_led(true);
      s_next = now + BLINK_SEQUENCE_ON_MS * 1000u;
    }
    return;
  }
  if (s_on && now - s_last >= BLINK_ACTIVITY_ON_US) set_led(false);
}
