/*
 * Bring-up pin test for the daughterboard's RP2354A (U2).
 *
 * With nothing on J1 (or the main board attached and no key pressed), every GPIO should simply follow its own
 * internal pull resistor, except two pins that have something attached on the daughterboard:
 *   GPIO0  VBUS_SENSE  divider from the host port's VBUS: high when powered from J2
 *   GPIO23 HAND        JP3 bridged to GND on the left half, open on the right
 * Those two are reported, not judged. Every other GPIO goes through three passes:
 *   1. pull-downs on:  a pin that still reads high is tied to 3V3 (or to a driven net)
 *   2. pull-ups on:    a pin that still reads low is tied to GND
 *   3. pull-ups on, each pin driven low in turn: any other pin that follows it is bridged to it
 * An open (unsoldered) pin passes all three, and so does an open ribbon wire: a matrix line only carries current
 * while a key on it is pressed, so boardtest.c proves those wires one key at a time.
 */
#include "pintest.h"

#include <stdarg.h>
#include <stdio.h>

#include "pico/stdlib.h"

#define VBUS_SENSE_GPIO 0
#define HAND_GPIO 23

typedef struct {
    uint8_t pin;      // U2 package pin
    const char *net;  // daughterboard net, NULL = not connected
    uint8_t j1;       // daughterboard J1 (ribbon) pin, 0 = not on J1
} gpio_info_t;

// From KiCad/ergokb-daughter (U2 pad -> net, J1 pin -> net)
static const gpio_info_t INFO[NUM_BANK0_GPIOS] = {  // index = GPIO number
    {2, "VBUS_SENSE", 0}, {3, NULL, 0},        {4, NULL, 0},        {5, NULL, 0},        {7, NULL, 0},
    {8, NULL, 0},        {9, NULL, 0},        {10, NULL, 0},       {12, "COL1", 3},     {13, "COL0", 4},
    {14, "COL2", 5},     {15, "LED_DATA", 6}, {16, "COL3", 7},     {17, "COL4", 8},     {18, NULL, 0},
    {19, NULL, 0},       {27, "COL6", 13},    {28, "ROW0", 14},    {29, "ROW1", 15},    {31, "ROW2", 16},
    {32, "COL5", 17},    {33, "ROW3", 18},    {34, NULL, 0},       {35, "HAND", 0},     {36, "LINK_TX", 0},
    {37, "LINK_RX", 0},  {40, NULL, 0},       {41, NULL, 0},       {42, NULL, 0},       {43, NULL, 0},
};

static char *out, *end;
static const char *const *labels;  // optional extra text per GPIO (e.g. what the main board calls the wire)

static uint32_t last_stuck_high;    // GPIOs that read high with their pull-down in the last run
static uint32_t last_stuck_low;     // GPIOs that read low with their pull-up in the last run

void pintest_set_labels(const char *const *l) { labels = l; }
uint32_t pintest_stuck_high_mask(void) { return last_stuck_high; }
uint32_t pintest_stuck_low_mask(void) { return last_stuck_low; }

static void say(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(out, (size_t)(end - out), fmt, ap);
    va_end(ap);
    if (n > 0) out += (n < end - out) ? n : (end - out - 1);
}

static void name(uint g) {
    say("GPIO%u %s (U2 pin %u", g, INFO[g].net ? INFO[g].net : "unused", INFO[g].pin);
    if (INFO[g].j1) say(", J1 pin %u", INFO[g].j1);
    say(")");
    if (labels && labels[g]) say(" = %s", labels[g]);
}

int pintest_run(char *buf, size_t len) {
    out = buf;
    end = buf + len;
    const uint32_t all = (1u << NUM_BANK0_GPIOS) - 1;
    const uint32_t judged = all & ~(1u << VBUS_SENSE_GPIO) & ~(1u << HAND_GPIO);

    for (uint g = 0; g < NUM_BANK0_GPIOS; g++) gpio_init(g);  // SIO input, pad isolation released

    // Pass 1: discharge every pin, then pull-downs. (Driving low first also clears the RP2350-E9 pull-down latch.)
    gpio_clr_mask(all);
    gpio_set_dir_out_masked(all);
    sleep_us(10);
    gpio_set_dir_in_masked(all);
    for (uint g = 0; g < NUM_BANK0_GPIOS; g++) gpio_set_pulls(g, false, true);
    sleep_ms(1);
    uint32_t stuck_high = gpio_get_all() & all;
    last_stuck_high = stuck_high;

    // Pass 2: pull-ups
    for (uint g = 0; g < NUM_BANK0_GPIOS; g++) gpio_set_pulls(g, true, false);
    sleep_ms(1);
    uint32_t stuck_low = ~gpio_get_all() & all;
    last_stuck_low = stuck_low;

    // Pass 3: drive one pin low at a time, see who follows. Only pins that passed 1 and 2 can be told apart.
    uint32_t testable = judged & ~stuck_high & ~stuck_low;
    uint32_t bridged[NUM_BANK0_GPIOS] = {0};
    for (uint g = 0; g < NUM_BANK0_GPIOS; g++) {
        if (!(testable & (1u << g))) continue;
        gpio_set_dir(g, GPIO_OUT);  // output latch is already 0
        sleep_us(50);
        bridged[g] = ~gpio_get_all() & testable & ~(1u << g);
        gpio_set_dir(g, GPIO_IN);
        sleep_us(50);
    }

    // Leave everything as after reset: inputs with pull-downs
    for (uint g = 0; g < NUM_BANK0_GPIOS; g++) gpio_set_pulls(g, false, true);

    int problems = 0;
    for (uint g = 0; g < NUM_BANK0_GPIOS; g++) {
        uint32_t bit = 1u << g;
        if (!(judged & bit)) continue;
        if (stuck_high & bit) {
            say("  FAULT ");
            name(g);
            say(" reads high with its pull-down: tied to 3V3 or a neighbouring signal\n");
            problems++;
        }
        if (stuck_low & bit) {
            say("  FAULT ");
            name(g);
            say(" reads low with its pull-up: tied to GND (or to HAND on the left half)\n");
            problems++;
        }
        for (uint h = g + 1; h < NUM_BANK0_GPIOS; h++) {
            if (bridged[g] & (1u << h)) {
                say("  FAULT ");
                name(g);
                say(" is bridged to ");
                name(h);
                say("\n");
                problems++;
            }
        }
    }
    if (!problems) say("  all %u other GPIOs clear: no shorts to 3V3 or GND, no bridges between pins\n",
                       (unsigned)__builtin_popcount(judged));
    // VBUS_SENSE is always driven by its divider (R10 holds it low when there's no host VBUS), so it should read the
    // same with either pull. If it follows the pulls instead, U2 pin 2 isn't connected to the divider.
    const uint32_t vb = 1u << VBUS_SENSE_GPIO;
    bool high_with_pulldown = stuck_high & vb, low_with_pullup = stuck_low & vb;
    if (high_with_pulldown && !low_with_pullup) {
        say("  info  ");
        name(VBUS_SENSE_GPIO);
        say(" high: host VBUS present\n");
    } else if (!high_with_pulldown && low_with_pullup) {
        say("  info  ");
        name(VBUS_SENSE_GPIO);
        say(" low: no host VBUS (powered from J3; if this is on J2, R9 and R16 are open)\n");
    } else {
        say("  FAULT ");
        name(VBUS_SENSE_GPIO);
        say(" follows the internal pulls, so nothing drives it: U2 pin 2 is not soldered to the R9/R16/R10 divider\n");
        problems++;
    }
    say("  info  ");
    name(HAND_GPIO);
    say(" %s\n", (stuck_low & (1u << HAND_GPIO)) ? "low: JP3 bridged = LEFT half" : "high: JP3 open = RIGHT half");
    return problems;
}
