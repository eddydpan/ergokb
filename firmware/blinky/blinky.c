/*
 * ergokb daughterboard bring-up "blinky".
 *
 * The daughterboard has no LED the MCU can drive (D2 is the power LED), so this:
 *   - runs a pin test at boot (pintest.c): GPIO shorts to 3V3/GND and bridges between QFN pins
 *   - prints a heartbeat over USB serial every 0.5 s: half (HAND jumper JP3), host VBUS, pin test, chip temperature
 *   - prints the full pin-test report when a terminal connects, and every 10 s
 *   - blinks the main board's SK6812 chain dim green, once the ribbon and main board are on
 *     (LED data on GPIO11 for the left half, GPIO18 for the right: the ribbon reverses pin order there)
 *
 * Build:  cmake -S firmware/blinky -B firmware/blinky/build -G Ninja && ninja -C firmware/blinky/build
 * Flash:  picotool load -v -x firmware/blinky/build/blinky.uf2   (add -f if blinky is already running)
 *         or hold BOOT (S2) while plugging into J2 (host port) and copy blinky.uf2 onto the RP2350 drive
 * Watch:  minicom -D /dev/ttyACM0      (quit: Ctrl-A then X)
 */
#include <stdio.h>

#include "hardware/adc.h"
#include "hardware/pio.h"
#include "pico/stdlib.h"
#include "pintest.h"
#include "ws2812.pio.h"

#define BRIGHTNESS 16  // of 255 per channel: ~28 x 1.7 mA, well inside the 500 mA USB budget

static void fill(PIO pio, uint sm, uint8_t r, uint8_t g, uint8_t b) {
    uint32_t grb = ((uint32_t)g << 16) | ((uint32_t)r << 8) | b;  // SK6812MINI-E takes G, R, B
    for (int i = 0; i < ERGOKB_NUM_LEDS; i++) {
        pio_sm_put_blocking(pio, sm, grb << 8u);  // left-aligned: the state machine shifts out MSB first
    }
}

static float chip_temp_c(void) {
    float v = adc_read() * 3.3f / 4096.0f;  // ADC_AVDD is the 3.3 V rail
    return 27.0f - (v - 0.706f) / 0.001721f;  // RP2350 datasheet, on-chip temperature sensor
}

int main(void) {
    stdio_init_all();

    static char report[2048];
    int problems = pintest_run(report, sizeof report);  // first, before any pin is set up for real

    gpio_init(ERGOKB_HAND_PIN);
    gpio_set_dir(ERGOKB_HAND_PIN, GPIO_IN);
    gpio_pull_up(ERGOKB_HAND_PIN);  // JP3 bridged pulls it to GND

    gpio_init(ERGOKB_VBUS_SENSE_PIN);
    gpio_set_dir(ERGOKB_VBUS_SENSE_PIN, GPIO_IN);
    gpio_pull_down(ERGOKB_VBUS_SENSE_PIN);  // the divider overrides it; if U2 pin 2 is open this reads "absent", not noise

    sleep_ms(1);  // let the pull-up settle before reading the jumper
    bool left = !gpio_get(ERGOKB_HAND_PIN);
    uint led_pin = left ? ERGOKB_LED_DATA_PIN : ERGOKB_LED_DATA_PIN_RIGHT;

    adc_init();
    adc_set_temp_sensor_enabled(true);
    adc_select_input(ADC_TEMPERATURE_CHANNEL_NUM);

    PIO pio = pio0;
    uint sm = 0;
    uint offset = pio_add_program(pio, &ws2812_program);
    ws2812_program_init(pio, sm, offset, led_pin, 800000.0f);

    bool on = false, was_connected = false;
    for (unsigned tick = 0;; tick++) {
        bool connected = stdio_usb_connected();
        if ((connected && !was_connected) || tick % 20 == 0) {
            printf("\n--- ergokb daughterboard pin test: %s ---\n%s\n", problems ? "PROBLEMS FOUND" : "PASS", report);
        }
        was_connected = connected;

        // Throw away anything typed at the terminal. Unread input fills the 64-byte USB receive buffer, after which
        // the PC can't send any more and programs waiting for their output to drain hang (minicom on Ctrl-A X).
        while (getchar_timeout_us(0) != PICO_ERROR_TIMEOUT) {
        }

        on = !on;
        fill(pio, sm, 0, on ? BRIGHTNESS : 0, 0);

        printf("ergokb blinky %u: %s half (HAND %s) | host VBUS %s | pin test %s | chip %.1f C | LEDs %s on GPIO%u\n",
               tick, left ? "LEFT" : "RIGHT", left ? "low" : "high",
               gpio_get(ERGOKB_VBUS_SENSE_PIN) ? "present" : "absent", problems ? "FAIL" : "pass",
               chip_temp_c(), on ? "on " : "off", led_pin);
        sleep_ms(500);
    }
}
