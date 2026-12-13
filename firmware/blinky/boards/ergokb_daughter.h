/*
 * Pico SDK board config for the ergokb daughterboard (KiCad/ergokb-daughter):
 * RP2354A = RP2350A (QFN-60) with 2 MB flash in the package, 12 MHz oscillator (IQXO-791) on XIN.
 * There is no user LED on this board (D2 is a power LED on +3V3), so stdio goes over USB.
 */
#ifndef _BOARDS_ERGOKB_DAUGHTER_H
#define _BOARDS_ERGOKB_DAUGHTER_H

pico_board_cmake_set(PICO_PLATFORM, rp2350)

#define ERGOKB_DAUGHTER
#define PICO_RP2350A 1

// --- pins (net names from the daughterboard schematic) ---
#define ERGOKB_VBUS_SENSE_PIN 0   // host VBUS through a 2/3 divider (R9 || R16 over R10): high when the host powers us
#define ERGOKB_LED_DATA_PIN 11    // SK6812MINI-E chain on the main board, J1 pin 6 (5 V level shifter is on the main board)
// The ribbon is straight, so on the right half (main board flipped) daughter J1 pin k meets main J1 pin 21-k:
// the main board's LED_DATA (its pin 6) arrives on daughter pin 15 = ROW1 = GPIO18. Rows/columns swap the same way.
#define ERGOKB_LED_DATA_PIN_RIGHT 18
#define ERGOKB_HAND_PIN 23        // JP3: bridged to GND = left half, open = right half (use the internal pull-up)
#define ERGOKB_LINK_TX_PIN 24     // UART1 TX to the other half (JP1/JP2 pick which USB-C data line it uses)
#define ERGOKB_LINK_RX_PIN 25     // UART1 RX
// key matrix: ROW0-ROW3 = GPIO 17, 18, 19, 21; COL0-COL6 = GPIO 9, 8, 10, 12, 13, 20, 16
#define ERGOKB_NUM_LEDS 28

// --- flash: in-package, same settings as the Pico 2 ---
#define PICO_BOOT_STAGE2_CHOOSE_W25Q080 1
#ifndef PICO_FLASH_SPI_CLKDIV
#define PICO_FLASH_SPI_CLKDIV 2
#endif
pico_board_cmake_set_default(PICO_FLASH_SIZE_BYTES, (2 * 1024 * 1024))
#ifndef PICO_FLASH_SIZE_BYTES
#define PICO_FLASH_SIZE_BYTES (2 * 1024 * 1024)
#endif

#endif
