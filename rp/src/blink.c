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
  set_led(true);
}

void blink_poll(void) {
  if (s_on && time_us_32() - s_last >= BLINK_ACTIVITY_ON_US) set_led(false);
}
