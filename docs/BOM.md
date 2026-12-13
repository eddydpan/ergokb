# ergokb Bill of Materials

What I ordered to build both halves of the keyboard, and why for the parts that matter.

Each half has a **main board** (28 keys and their LEDs), a **daughterboard** (microcontroller, power, USB), a
20-wire ribbon joining the two, and a printed **case and plate**. Both halves use the same boards: the main board
is reversible and is flipped for the right half. I assembled the boards myself.

| Source | What | Paid by |
|---|---|---|
| DigiKey | Electronics, ribbon, cables, screws ([`digikey-cart.csv`](digikey-cart.csv)) | School budget (class order) |
| PCBWay | Main board and daughterboard | School budget (class order) |
| Typeractive | Switches and hotswap sockets | Me |
| Lab | Solder-paste stencils, printed case, plate and keycaps; inserts, solder, flux | Lab |

My share of the DigiKey and PCBWay orders came to about **$155** in total, shipping included: **$108.53** for the
parts and **$35.85** for the boards. Both went in a group class order, which split the shipping fees, and shipped
USPS at the default tier (the one below express).

The `#` column matches the `ergokb #N` reference on each DigiKey line.

## Why these parts

**Kailh Choc v1 switches and hotswap sockets.** Low-profile switches keep the keyboard thin. The footprints, the
13.8 mm plate cutouts and the keycaps are all built for Choc v1, so Choc v2 and Gateron low-profile switches do not
fit. The sockets let switches be swapped without soldering, so other weights can be tried or mixed later. I went
with White (clicky).

**SK6812MINI-E RGB LEDs.** One per key. They mount upside down in a cutout in the board and shine up through it,
under the switch. Each LED has its own driver, so one data line runs through all 28. I bought 14 spares
because these are the parts most likely to die from heat during soldering.

**SN74AHCT1G125 level shifter.** The LEDs run at 5 V and need a data signal close to 5 V. The microcontroller
outputs 3.3 V. This buffer reads 3.3 V as high and outputs 5 V. The reversible main board has a footprint on each
face, and each half only fills the one that ends up facing down.

**RP2354A microcontroller.** An RP2350 with 2 MB of flash inside the package, so the board needs no separate flash
chip. I already had three. The 12 MHz oscillator and the 3.3 µH inductor (for the chip's built-in core regulator)
follow the Raspberry Pi Pico 2 design.

**Two USB-C ports per half, each with a USBLC6 ESD clamp.** One port goes to the computer. The other joins the two
halves with an ordinary USB-C cable, which carries 5 V, ground and two data wires (used as serial TX/RX through
330 Ω resistors). Both ports are exposed to the outside, so both get ESD protection.

**LM66100 ideal diode.** Either half can be the one plugged into the computer. The ideal diode passes the
computer's 5 V onto the board and blocks 5 V from the other half (coming in over the link) from flowing back into
the USB port. It drops far less voltage than a regular diode.

**MCP1702 3.3 V regulator.** Powers the microcontroller from 5 V. The LEDs run directly from 5 V.

**20-way 1.27 mm ribbon cable.** Joins each main board to its daughterboard. It is soldered straight into a row of
20 holes on each board.

**PCBs from PCBWay.** Both boards are 2-layer FR-4 with lead-free HASL finish. Five is PCBWay's minimum, which
leaves three spares of each.

**Solder-paste stencils.** My professor made these on the lab's laser cutter from our paste-layer Gerbers, in mylar
and MDF: one for the daughterboard and one for each face of the main board. With them, both boards could be pasted
and reflowed instead of hand soldered, which matters most for the daughterboard's 0.4 mm-pitch QFN-60.

**Quantities.** Cheap passives are rounded up to DigiKey's price breaks (10, 25 or 100), where the extra parts cost
almost nothing. 0402 parts get more spares because they are easy to lose.

## Main board (per half)

| # | Part | Value | Refs | Per half | Bought | Ordered MPN |
|---|---|---|---|---:|---:|---|
| 1 | Key switch | Kailh Choc v1 White, clicky | S1-S28 | 28 | 60 | Kailh PG1350 White |
| 2 | Hotswap socket | Kailh Choc | S1-S28 | 28 | 60 | Kailh CPG135001S30 |
| 3 | Diode | 1N4148W, SOD-123 | D1-D28 | 28 | 100 | onsemi MMSD4148T1G * |
| 4 | RGB LED | SK6812MINI-E, reverse mount | LED1-LED28 | 28 | 70 | OPSCO SK6812MINI-E |
| 5 | Level shifter | 74AHCT1G125, SOT-23-5 | U4 (left) or U5 (right) | 1 | 5 | TI SN74AHCT1G125DBVR |

The left half populates the back-face shifter set (U4, C29, C30, R12) and the right half the front-face set
(U5, C31, C32, R13).

## Used on both boards (per half)

| # | Part | Value | Refs | Per half | Bought | Ordered MPN |
|---|---|---|---|---:|---:|---|
| 6 | Capacitor | 100 nF X7R, 0603 | main C1-C28, C29/C31; daughter C4, C5, C12 | 32 | 100 | Yageo CC0603JRX7R9BB104 * |
| 7 | Resistor | 330 Ω, 0603 | main R12/R13; daughter R12, R13 | 3 | 10 | Panasonic ERJ-3EKF3300V * |
| 8 | Capacitor | 10 µF X5R, 0603 | main C30/C32; daughter C15, C16 | 3 | 10 | Taiyo Yuden TMK107BBJ106MA-T * |

## Daughterboard (per half)

| # | Part | Value | Refs | Per half | Bought | Ordered MPN |
|---|---|---|---|---:|---:|---|
| 9 | Microcontroller | RP2354A, QFN-60 | U2 | 1 | (had 3) | Raspberry Pi SC1511-A4 |
| 10 | Oscillator | 12 MHz, 2.5 x 2.0 mm | X1 | 1 | 3 | Würth 831056289 |
| 11 | Inductor | 3.3 µH, 2016 | L1 | 1 | 5 | Abracon AOTA-B201610S3R3-101-T |
| 12 | LDO regulator | 3.3 V 250 mA, SOT-23 | U3 | 1 | 5 | Microchip MCP1702T-3302E/CB |
| 13 | Ideal diode | 1.5 A, SC-70-6 | U5 | 1 | 5 | TI LM66100DCKT * |
| 14 | Capacitor | 4.7 µF 25 V, 0603 | C3, C17 | 2 | 10 | TDK C1608X5R1E475K080AC |
| 15 | Capacitor | 4.7 µF 10 V, 0402 | C1, C2, C11, C13 | 4 | 20 | TDK C1005X5R1A475K050BC * |
| 16 | Capacitor | 100 nF, 0402 | C6-C10, C14 | 6 | 25 | Walsin 0402X104K500CT |
| 17 | Resistor | 5.1 kΩ, 0603 | R1, R2, R9, R10, R16 | 5 | 15 | Yageo RC0603FR-075K1L |
| 18 | Resistor | 5.1 kΩ, 0402 (USB CC) | R4, R5 | 2 | 10 | Yageo RC0402FR-075K1L * |
| 19 | Resistor | 1 kΩ, 0603 | R3 | 1 | 10 | Panasonic ERJ-3EKF1001V |
| 20 | Resistor | 1 kΩ, 0402 | R11 | 1 | 10 | TE CRGCQ0402F1K0 |
| 21 | Resistor | 27 Ω, 0402 (USB D+/D-) | R6, R7 | 2 | 10 | Panasonic ERJ-2RKF27R0X |
| 22 | Resistor | 33 Ω, 0402 | R8 | 1 | 10 | Yageo RC0402FR-0733RL |
| 23 | Tactile switch | RESET, BOOT | S1, S2 | 2 | 6 | Omron B3U-1000P |
| 24 | Power LED | Green, 0805 | D2 | 1 | 5 | Lite-On LTST-C170TGKT |
| 25 | USB-C receptacle | USB 2.0 | J2, J3 | 2 | 6 | GCT USB4105-GF-A |
| 26 | ESD protection | USBLC6, SOT-23-6 | U1, U4 | 2 | 6 | ST USBLC6-2SC6Y * |

Solder jumpers JP1-JP3, test points TP1-TP3 and mounting holes need no parts. That makes 187 parts per half.

\* Out of stock at DigiKey when I ordered (19 Nov 2026), so I bought an equivalent. The boards were designed around:

| # | Designed with | Note on the part ordered |
|---|---|---|
| 3 | Diodes Inc. 1N4148W-7-F | |
| 6 | Samsung CL10B104JB8NNNC | |
| 7 | Yageo RC0603FR-07330RL | |
| 8 | Murata GRM188R61E106KA73D | ±20%, 1.0 mm tall |
| 13 | TI LM66100DCKR | Same chip, sold on a smaller reel |
| 15 | Samsung CL05A475KP5NRNC | |
| 18 | Yageo AC0402FR-075K1L | |
| 26 | ST USBLC6-2SC6 | Automotive-grade version |

## Cables and hardware

| # | Part | Description | Bought | Ordered MPN |
|---|---|---|---:|---|
| 27 | Ribbon cable | 20-way, 1.27 mm pitch, 28 AWG, rainbow; ~60 mm per half | 2 ft | Assmann AWG28-20/F/300 |
| 36 | Screw | M2 x 5 mm pan head, for the plate and daughterboard | 100 | BFirst MPMS 002 0005 PH |
| 37 | USB-C cable, link | C to C, 1 m, all data pins wired | 1 | Adafruit 4199 |
| 38 | USB cable, host | A to C, 1 m | 1 | Adafruit 4474 |
| 35 | Heat-set insert | M2 x 3 mm brass, 9 per half (5 plate + 4 daughterboard) | from the lab | |

Any standard USB-C to C cable works for the link: it only uses 5 V, ground and D+/D-.

## Boards (PCBWay)

| # | Board | Spec | Ordered |
|---|---|---|---:|
| 29 | Main board | 2 layers, FR-4 1.6 mm, 1 oz, lead-free HASL, 120.6 x 116.7 mm | 5 |
| 30 | Daughterboard | 2 layers, FR-4 1.6 mm, 1 oz, lead-free HASL, 42.0 x 37.0 mm | 5 |

## Made in the lab

| # | Part | Per half | How |
|---|---|---:|---|
| 31 | Top plate | 1 | PLA on the lab's Prusa MINI; 1.2 mm thick where the switches clip in |
| 33 | Case tray | 1 | PLA on the lab's Prusa MINI; 4.5° wedge, mirrored for the right half |
| 34 | Keycaps | 28 | Resin on a Formlabs Form 3; my own low-profile Choc v1 design ([`cad/keycaps/`](../cad/keycaps/)) |
| 32 | Solder-paste stencils | - | Laser-cut by my professor in mylar and MDF from our paste Gerbers: daughterboard top, and each face of the main board |
