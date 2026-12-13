/*
 * Bring-up pin test: finds solder bridges on the RP2354A's GPIO pins (U2, QFN-60, 0.4 mm pitch).
 * Run it once at boot, before anything else sets up GPIOs. Don't hold any keys while the board boots.
 */
#ifndef ERGOKB_PINTEST_H
#define ERGOKB_PINTEST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Tests GPIO0-29 and writes a readable report into buf. Returns the number of problems found (0 = all clear).
// Afterwards every GPIO is an input with the reset-default pull-down.
int pintest_run(char *buf, size_t len);

// Optional: labels[g] is appended to GPIO g's name in the report (NULL entries and a NULL array are skipped).
// The array must stay valid while pintest_run() runs.
void pintest_set_labels(const char *const *labels);

// GPIOs that read high with their pull-down in the last run (tied to 3V3 or +5V; bit g = GPIO g). Never drive these
// low: a GPIO bridged to +5V would short the rail through the pin driver.
uint32_t pintest_stuck_high_mask(void);

// GPIOs that read low with their pull-up in the last run (tied to GND, or HAND on the left half). Never drive these high.
uint32_t pintest_stuck_low_mask(void);

#endif
