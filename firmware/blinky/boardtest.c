/*
 * ergokb bring-up test for one assembled half: daughterboard + ribbon + main board.
 * A standalone Pico SDK program, separate from the real keyboard firmware: flash that over it when you're done.
 *
 * What it checks:
 *   1. At boot, before any pin is set up: the pin test (pintest.c). With the main board on, it finds bridged
 *      neighbouring ribbon wires / J1 joints and wires shorted to GND or to a supply. Don't press keys while it boots.
 *   2. LEDs: at power-on every LED shows red, green, blue, then white for 0.4 s each (every colour die of every LED).
 *      'c' walks a single lit LED down the data chain, to find where the chain breaks.
 *   3. Keys and ribbon continuity: a matrix wire only carries current while a key on it is pressed, so each key
 *      press proves its COL wire and its ROW wire end to end. Press every key (a switch, or tweezers across the two
 *      contacts of its hot-swap socket). Its LED goes blue while held, then green once it has passed. The terminal
 *      names the key, its wires and GPIOs, and tallies which of the 11 matrix wires are proven.
 *      The matrix is scanned in both directions, so a backwards or shorted diode shows up as that, not as a dead key.
 *
 * Build:  ninja -C firmware/blinky/build        (makes boardtest.uf2 next to blinky.uf2)
 * Flash:  picotool load -v -x firmware/blinky/build/boardtest.uf2 -f
 * Watch:  minicom -o -c on -D /dev/ttyACM0      (quit: Ctrl-A then X). Type ? for the commands.
 *         -o: without it minicom types its modem init string "AT S7=45 S0=0 L1 V1 X4 &c1 E1 Q0" into the board,
 *         and its '=' and 'c' are commands here (brightness up twice, LED chase). Input for the first few seconds
 *         after a terminal connects is dropped for that reason anyway.
 *
 * Pin map and key/LED tables come from the KiCad boards (ergokb-daughter, ergokb-main), checked 2026-12-06.
 */
#include <stdio.h>
#include <string.h>

#include "hardware/pio.h"
#include "pico/stdlib.h"
#include "pintest.h"
#include "ws2812.pio.h"

#define NUM_COLS 7
#define NUM_ROWS 4
#define NUM_LINES (NUM_COLS + NUM_ROWS)  // matrix line i: COL i for i < 7, then ROW0-3
#define ROW_LINE(r) (NUM_COLS + (r))
#define NUM_KEYS 28
#define SCAN_US 1000          // one full matrix scan per millisecond
#define DEBOUNCE_SCANS 5      // a new reading must hold for 5 scans in a row before it counts
#define BRIGHT_DEFAULT 16     // of 255 per channel
#define BRIGHT_MAX 64         // 28 LEDs at full white and 64 stay well inside the 500 mA USB budget
#define LED_FRAME_MS 20
#define CHASE_MS 400
#define CONNECT_QUIET_MS 4000  // input dropped this long after a terminal connects (minicom's init string; see top)

// ---------------------------------------------------------------------------------------------------------------
// Boards

// J1 pin -> net; the same on both boards. Pins 1, 2, 19, 20 are +5V and 9-12 are GND.
static const char *const J1_NET[21] = {
    [3] = "COL1", [4] = "COL0", [5] = "COL2", [6] = "LED_DATA", [7] = "COL3", [8] = "COL4",
    [13] = "COL6", [14] = "ROW0", [15] = "ROW1", [16] = "ROW2", [17] = "COL5", [18] = "ROW3",
};

// Daughterboard J1 pin -> RP2354A GPIO and U2 package pad
typedef struct {
    uint8_t j1, gpio, u2pad;
} wire_t;
static const wire_t WIRES[] = {
    {3, 8, 12},   {4, 9, 13},   {5, 10, 14},  {6, 11, 15},  {7, 12, 16},  {8, 13, 17},
    {13, 16, 27}, {14, 17, 28}, {15, 18, 29}, {16, 19, 31}, {17, 20, 32}, {18, 21, 33},
};
#define NUM_WIRES (sizeof WIRES / sizeof WIRES[0])

// Main board: switch number Sn at COLc / ROWr (COL2ROW: diode cathode on the ROW). ROW0 = num row ... ROW3 = bottom.
static const uint8_t KEY_AT[NUM_COLS][NUM_ROWS] = {
    {24, 23, 22, 21}, {20, 19, 18, 17}, {4, 3, 2, 1}, {8, 7, 6, 5}, {12, 11, 10, 9}, {16, 15, 14, 13}, {25, 26, 27, 28},
};
static const char *const LINE_NAME[NUM_LINES] = {"COL0", "COL1", "COL2", "COL3", "COL4", "COL5",
                                                 "COL6", "ROW0", "ROW1", "ROW2", "ROW3"};
static const char *const COL_NAME[NUM_COLS] = {"outer", "pinky", "ring", "middle", "index", "inner", "thumb"};
static const char *const ROW_NAME[NUM_ROWS] = {"num", "top", "home", "bottom"};
static const char *const THUMB_NAME[NUM_ROWS] = {"home", "curl", "palm", "extra"};  // S25-S28 = COL6 ROW0-3

// LED chain: the shifter feeds LED27, and position i in the chain is LED number CHAIN[i]. LEDn sits under switch Sn.
static const uint8_t CHAIN[NUM_KEYS] = {27, 26, 28, 25, 13, 14, 15, 16, 12, 11, 10, 9, 5, 6,
                                        7,  8,  4,  3,  2,  1,  17, 18, 19, 20, 24, 23, 22, 21};

// Key grid for the left half seen from the switch side (the right half is its mirror image). 0 = no key.
// S28, the extra thumb, sits below between S26 and S25 and is drawn separately.
static const uint8_t GRID[5][6] = {
    {24, 20, 4, 8, 12, 16}, {23, 19, 3, 7, 11, 15}, {22, 18, 2, 6, 10, 14}, {21, 17, 1, 5, 9, 13}, {0, 0, 0, 27, 26, 25},
};

static uint8_t key_col[NUM_KEYS + 1], key_row[NUM_KEYS + 1];

// The ribbon is straight. Left half: daughter J1 pin k meets main J1 pin k. Right half: the main board is flipped,
// so daughter pin k meets main pin 21 - k. Built from the tables above, so there's one source of truth.
static bool jp3_left;  // what the HAND jumper says (map.left can differ after an 'h' swap)

static struct {
    bool left;
    uint8_t gpio[NUM_LINES], dj1[NUM_LINES], mj1[NUM_LINES];  // per matrix line: GPIO, daughter J1 pin, main J1 pin
    uint8_t led_gpio, led_dj1, led_mj1;
    uint16_t no_drive;  // lines the pin test found tied high: never driven low
} map;

static bool build_map(bool left) {
    memset(&map, 0, sizeof map);
    map.left = left;
    uint16_t found = 0;
    bool led = false;
    for (unsigned w = 0; w < NUM_WIRES; w++) {
        uint8_t dj1 = WIRES[w].j1, mj1 = left ? dj1 : 21 - dj1;
        const char *net = J1_NET[mj1];
        if (net[0] == 'L') {
            map.led_gpio = WIRES[w].gpio;
            map.led_dj1 = dj1;
            map.led_mj1 = mj1;
            led = true;
            continue;
        }
        int line = (net[0] == 'R' ? NUM_COLS : 0) + (net[3] - '0');
        map.gpio[line] = WIRES[w].gpio;
        map.dj1[line] = dj1;
        map.mj1[line] = mj1;
        found |= 1u << line;
    }
    return led && found == (1u << NUM_LINES) - 1;
}

// Pin-test labels: what each daughterboard GPIO is called on the main board in this half
static char label_text[NUM_BANK0_GPIOS][40];
static const char *labels[NUM_BANK0_GPIOS];

static void build_labels(void) {
    for (unsigned w = 0; w < NUM_WIRES; w++) {
        uint8_t g = WIRES[w].gpio, mj1 = map.left ? WIRES[w].j1 : 21 - WIRES[w].j1;
        snprintf(label_text[g], sizeof label_text[g], "main %s at main J1 pin %u", J1_NET[mj1], mj1);
        labels[g] = label_text[g];
    }
}

static uint8_t wire_mj1(int w) { return map.left ? WIRES[w].j1 : 21 - WIRES[w].j1; }

static int wire_line(int w) {  // matrix line carried by ribbon wire w in this half, -1 for the LED data wire
    const char *net = J1_NET[wire_mj1(w)];
    if (net[0] == 'L') return -1;
    return (net[0] == 'R' ? NUM_COLS : 0) + (net[3] - '0');
}

static const char *line_desc(int i) {  // "ROW1 (GPIO11, J1 pin 6 daughter / 15 main)"; 4 can be used in one printf
    static char buf[4][48];
    static unsigned k;
    char *b = buf[k++ & 3];
    snprintf(b, sizeof buf[0], "%s (GPIO%u, J1 pin %u daughter / %u main)", LINE_NAME[i], map.gpio[i], map.dj1[i],
             map.mj1[i]);
    return b;
}

static const char *key_name(uint8_t s) {
    static char buf[16];
    if (key_col[s] == 6) snprintf(buf, sizeof buf, "%s thumb", THUMB_NAME[key_row[s]]);
    else snprintf(buf, sizeof buf, "%s %s", COL_NAME[key_col[s]], ROW_NAME[key_row[s]]);
    return buf;
}

// ---------------------------------------------------------------------------------------------------------------
// LEDs

static PIO pio = pio0;
static uint sm = 0, pio_offset;
static bool leds_enabled;
static uint32_t frame[NUM_KEYS];  // GRB, by chain position
static uint8_t bright = BRIGHT_DEFAULT;

enum { MODE_KEYS, MODE_CHASE, MODE_SOLID, MODE_PROBE };
static int mode = MODE_KEYS;
// MODE_PROBE: one ribbon wire (index into WIRES) is a plain GPIO output, flipped slowly so a multimeter can follow it
static int probe_wire = -1;
static bool probe_high;
static absolute_time_t next_probe;
#define PROBE_MS 3000
static uint8_t solid_r, solid_g, solid_b;  // in units of `bright`: 0 or 1
static int chase_pos;
static bool chase_auto = true;
static absolute_time_t next_step;

static void put(int i, uint8_t r, uint8_t g, uint8_t b) {
    frame[i] = ((uint32_t)g << 16) | ((uint32_t)r << 8) | b;  // SK6812MINI-E takes G, R, B
}

static void led_show(void) {
    if (!leds_enabled) return;
    for (int i = 0; i < NUM_KEYS; i++) pio_sm_put_blocking(pio, sm, frame[i] << 8u);  // MSB first, left-aligned
}

static void fill(uint8_t r, uint8_t g, uint8_t b) {
    for (int i = 0; i < NUM_KEYS; i++) put(i, r, g, b);
}

// ---------------------------------------------------------------------------------------------------------------
// Matrix scan

typedef struct {
    uint16_t idle;             // lines that read low with nothing driven
    uint16_t conn[NUM_LINES];  // bit b of conn[a]: line b read low while line a was driven low
} snap_t;

enum { K_UP = 0, K_OK = 1, K_REVERSED = 2, K_BOTH = 3 };  // bit 0: ROW->COL (normal key), bit 1: COL->ROW
static uint8_t key_now[NUM_KEYS + 1];
static bool key_passed[NUM_KEYS + 1], key_failed[NUM_KEYS + 1];
static int keys_passed, keys_failed;
static uint16_t lines_proven;
static bool grid_due, all_pass_shown;
static snap_t last_raw, stable;
static int same_count;

static uint16_t read_low(void) {
    uint32_t all = gpio_get_all();
    uint16_t m = 0;
    for (int i = 0; i < NUM_LINES; i++)
        if (!(all & (1u << map.gpio[i]))) m |= 1u << i;
    return m;
}

static void scan(snap_t *s) {
    s->idle = read_low();
    for (int a = 0; a < NUM_LINES; a++) {
        if (map.no_drive & (1u << a)) {
            s->conn[a] = 0;
            continue;
        }
        gpio_set_dir(map.gpio[a], GPIO_OUT);  // output latch is 0, so this drives the line low
        busy_wait_us(10);
        s->conn[a] = read_low() & ~(1u << a);
        gpio_set_dir(map.gpio[a], GPIO_IN);  // let the pull-ups bring every line back high before the next one
        busy_wait_us(40);
    }
}

static void setup_pins(void) {
    pio_sm_set_enabled(pio, sm, false);
    uint32_t high = pintest_stuck_high_mask();
    map.no_drive = 0;
    for (int i = 0; i < NUM_LINES; i++) {
        gpio_init(map.gpio[i]);  // SIO input, output latch 0
        gpio_pull_up(map.gpio[i]);
        if (high & (1u << map.gpio[i])) map.no_drive |= 1u << i;
    }
    // A data line tied high would fight the PIO driving it low between frames, so leave it alone
    leds_enabled = !(high & (1u << map.led_gpio));
    if (mode == MODE_PROBE) mode = MODE_KEYS;  // every pin is set up from scratch here, the probed one included
    probe_wire = -1;
    if (leds_enabled) ws2812_program_init(pio, sm, pio_offset, map.led_gpio, 800000.0f);
    memset(&last_raw, 0, sizeof last_raw);
    memset(&stable, 0, sizeof stable);
    memset(key_now, 0, sizeof key_now);
    same_count = 0;
}

static void clear_results(void) {
    memset(key_passed, 0, sizeof key_passed);
    memset(key_failed, 0, sizeof key_failed);
    keys_passed = keys_failed = 0;
    lines_proven = 0;
    all_pass_shown = false;
}

// ---------------------------------------------------------------------------------------------------------------
// Terminal output

static void print_cell(uint8_t s) {
    if (!s) {
        printf("       ");
        return;
    }
    // The brackets carry the meaning; the ANSI colours are extra (minicom shows them with -c on)
    const char *fmt = " S%u", *color = "";
    if (key_now[s]) {
        fmt = ">S%u<", color = "\033[7m";  // inverse
    } else if (key_failed[s]) {
        fmt = "!S%u!", color = "\033[1;31m";  // bold red
    } else if (key_passed[s]) {
        fmt = "[S%u]", color = "\033[32m";  // green
    }
    char t[8];
    snprintf(t, sizeof t, fmt, s);
    printf(" %s%-5s\033[0m ", color, t);
}

static void print_grid(void) {
    printf("\n  %s half, seen from the switch side\n         ", map.left ? "LEFT" : "RIGHT");
    for (int j = 0; j < 6; j++) printf(" %-6s", COL_NAME[map.left ? j : 5 - j]);
    printf("\n");
    for (int r = 0; r < 5; r++) {
        printf("  %-7s", r < 4 ? ROW_NAME[r] : "thumb");
        for (int j = 0; j < 6; j++) print_cell(GRID[r][map.left ? j : 5 - j]);
        printf("\n");
    }
    printf("%*s", map.left ? 9 + 7 * 4 + 3 : 9 + 3, "");  // S28 below, between curl (S26) and home (S25)
    print_cell(28);
    printf("\n  [S5] passed   >S5< held   !S5! fault   S5 not tested yet\n");
    printf("  keys passed %d/%d, faults %d\n", keys_passed, NUM_KEYS, keys_failed);
    int proven = __builtin_popcount(lines_proven);
    printf("  matrix wires proven %d/%d", proven, NUM_LINES);
    if (proven < NUM_LINES) {
        printf("; not yet:");
        for (int i = 0; i < NUM_LINES; i++)
            if (!(lines_proven & (1u << i))) printf(" %s", LINE_NAME[i]);
    }
    printf("\n  LED_DATA, +5V and GND are proven when the LEDs light\n\n");
}

static void print_map(void) {
    printf("\npin map: %s half (JP3 is %s = %s; 'h' swaps). Ribbon is straight: daughter J1 pin k = main J1 "
           "pin %s\n",
           map.left ? "LEFT" : "RIGHT", jp3_left ? "bridged" : "open", jp3_left ? "LEFT" : "RIGHT",
           map.left ? "k" : "21-k");
    printf("  daughter J1  GPIO  main J1  main net   status\n");
    for (unsigned w = 0; w < NUM_WIRES; w++) {
        uint8_t dj1 = WIRES[w].j1, g = WIRES[w].gpio, mj1 = map.left ? dj1 : 21 - dj1;
        const char *net = J1_NET[mj1], *status;
        if (net[0] == 'L') status = leds_enabled ? "proven if the LEDs light" : "TIED HIGH: LEDs disabled";
        else {
            int line = (net[0] == 'R' ? NUM_COLS : 0) + (net[3] - '0');
            status = (map.no_drive & (1u << line))    ? "TIED HIGH: not scanned"
                     : (lines_proven & (1u << line)) ? "proven"
                                                     : "not proven yet";
        }
        printf("  %8u     %4u  %7u  %-9s  %s\n", dj1, g, mj1, net, status);
    }
    printf("  +5V: daughter J1 1 2 19 20 = main %s     GND: daughter 9-12 = main %s\n\n",
           map.left ? "1 2 19 20" : "20 19 2 1", map.left ? "9-12" : "12-9");
}

static void print_help(void) {
    printf("commands:\n"
           "  k      key test (default): press every key; its LED is blue while held, green once passed\n"
           "  c      LED chase: one LED at a time down the data chain (space pauses, . and , step)\n"
           "  r g b w  all LEDs red / green / blue / white      o  all off\n"
           "  d      wire probe: one ribbon wire flips high/low every 3 s, to follow it with a multimeter\n"
           "         (starts on LED data; n = next wire)\n"
           "  + -    brightness (now %u, max %u)\n"
           "  s      key grid + tally      p  pin map      t  re-run the pin test (release all keys first)\n"
           "  x      forget key results    h  swap the LEFT/RIGHT pin map (normally JP3 decides)      ?  help\n\n",
           bright, BRIGHT_MAX);
}

// ---------------------------------------------------------------------------------------------------------------
// Turning scan results into findings

static void mark_failed(uint8_t s) {
    if (key_failed[s]) return;
    key_failed[s] = true;
    keys_failed++;
    grid_due = true;
}

static void report_key(uint8_t s, uint8_t st) {
    uint8_t c = key_col[s], r = key_row[s];
    const char *col = line_desc(c), *row = line_desc(ROW_LINE(r));
    switch (st) {
    case K_UP:
        printf("  release S%u\n", s);
        break;
    case K_OK: {
        bool first = !key_passed[s];
        if (first) {
            key_passed[s] = true;
            keys_passed++;
            grid_due = true;
        }
        lines_proven |= (1u << c) | (1u << ROW_LINE(r));
        printf("  S%-2u %-13s COL%u x ROW%u (GPIO%u x GPIO%u)  OK%s   keys %d/%d, wires %d/%d\n", s, key_name(s), c, r,
               map.gpio[c], map.gpio[ROW_LINE(r)], first ? "" : " again", keys_passed, NUM_KEYS,
               __builtin_popcount(lines_proven), NUM_LINES);
        break;
    }
    case K_REVERSED:
        mark_failed(s);
        printf("  S%-2u %-13s FAULT: conducts only from COL to ROW, so diode D%u is in backwards (its band goes on "
               "the silkscreen bar, pad 1, the ROW side)\n        %s, %s\n",
               s, key_name(s), s, col, row);
        break;
    case K_BOTH:
        mark_failed(s);
        printf("  S%-2u %-13s FAULT: conducts both ways: D%u is shorted or bypassed (a bridge across its pads, or "
               "from the socket to the ROW).\n        If this shows with no key pressed, the two wires are bridged "
               "instead (ribbon / J1): %s, %s\n",
               s, key_name(s), s, col, row);
        break;
    }
}

static void process(const snap_t *old, const snap_t *now) {
    // Lines that read low with nothing driving them
    uint16_t went_low = now->idle & ~old->idle, went_high = old->idle & ~now->idle;
    for (int i = 0; i < NUM_LINES; i++) {
        if (went_low & (1u << i))
            printf("  FAULT: %s reads low with nothing driving it: shorted to GND (daughter J1 pins 9-12 are "
                   "GND)\n",
                   line_desc(i));
        if (went_high & (1u << i)) printf("  %s is high again\n", line_desc(i));
    }

    uint16_t c_old[NUM_LINES], c_now[NUM_LINES];  // ignore lines stuck low: they'd look connected to everything
    for (int a = 0; a < NUM_LINES; a++) {
        c_old[a] = old->conn[a] & ~old->idle;
        c_now[a] = now->conn[a] & ~now->idle;
    }

    // Keys: every COL/ROW pair is a key
    for (int c = 0; c < NUM_COLS; c++) {
        for (int r = 0; r < NUM_ROWS; r++) {
            uint8_t s = KEY_AT[c][r];
            uint8_t st = ((c_now[ROW_LINE(r)] >> c) & 1) | (((c_now[c] >> ROW_LINE(r)) & 1) << 1);
            if (st == key_now[s]) continue;
            key_now[s] = st;
            report_key(s, st);
        }
    }

    // Two COLs or two ROWs connected to each other
    for (int a = 0; a < NUM_LINES; a++) {
        for (int b = a + 1; b < NUM_LINES; b++) {
            if ((a < NUM_COLS) != (b < NUM_COLS)) continue;
            bool was = ((c_old[a] >> b) | (c_old[b] >> a)) & 1, is = ((c_now[a] >> b) | (c_now[b] >> a)) & 1;
            if (is && !was)
                printf("  FAULT: %s and %s are connected: bridged ribbon wires / J1 joints, a bridge on the main "
                       "board, or two held keys with bad diodes\n",
                       line_desc(a), line_desc(b));
            if (was && !is) printf("  %s and %s are apart again\n", LINE_NAME[a], LINE_NAME[b]);
        }
    }

    bool any_held = false;
    for (int s = 1; s <= NUM_KEYS; s++) any_held |= key_now[s] != K_UP;
    if (grid_due && !any_held) {
        grid_due = false;
        print_grid();
        if (keys_passed == NUM_KEYS && !keys_failed && !all_pass_shown) {
            all_pass_shown = true;
            printf("  *** ALL %d KEYS PASS: switches, diodes and all %d matrix ribbon wires work ***\n\n", NUM_KEYS,
                   NUM_LINES);
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------

static void render(void) {
    uint8_t B = bright, d = bright / 3 ? bright / 3 : 1;
    for (int i = 0; i < NUM_KEYS; i++) {
        uint8_t s = CHAIN[i];
        uint8_t on = i == chase_pos ? B : 0;
        if (mode == MODE_SOLID) put(i, solid_r * B, solid_g * B, solid_b * B);
        else if (mode == MODE_CHASE) put(i, on, on, on);
        else if (key_now[s] == K_OK) put(i, 0, 0, B);  // held: blue
        else if (key_now[s]) put(i, B, 0, B);         // held, bad diode: magenta
        else if (key_failed[s]) put(i, B, 0, 0);      // failed: red
        else if (key_passed[s]) put(i, 0, B, 0);      // passed: green
        else put(i, d, d, d);                         // not tested yet: dim white
    }
}

static void chase_print(void) {
    uint8_t s = CHAIN[chase_pos];
    printf("  chain #%-2d LED%-2u (under S%u, %s)\n", chase_pos, s, s, key_name(s));
}

static void run_pintest(char *report, size_t len, bool print) {
    int problems = pintest_run(report, len);
    setup_pins();
    if (print) printf("\n--- pin test: %s ---\n%s\n", problems ? "PROBLEMS FOUND" : "PASS", report);
}

static void probe_print(void) {
    const wire_t *w = &WIRES[probe_wire];
    const char *net = J1_NET[wire_mj1(probe_wire)];
    int line = wire_line(probe_wire);
    if (!probe_high) {
        printf("  %-8s LOW:  0 V at all of those points\n", net);
    } else if (line < 0) {
        const char *u = map.left ? "U4" : "U5", *r = map.left ? "R12" : "R13";
        printf("  %-8s HIGH: 3.3 V at U2 pad %u, daughter J1 pin %u, main J1 pin %u and %s pin 2;\n"
               "                 ~5 V at %s pin 4, both ends of %s, and LED27's DIN pad\n",
               net, w->u2pad, w->j1, wire_mj1(probe_wire), u, u, r);
    } else {
        printf("  %-8s HIGH: 3.3 V at U2 pad %u, daughter J1 pin %u, main J1 pin %u and every %s\n", net, w->u2pad,
               w->j1, wire_mj1(probe_wire), line >= NUM_COLS ? "diode band (cathode) in that row" : "socket tab wired to that column");
    }
}

// Put wire w back to normal use: the LED data wire to the PIO, a matrix wire to an input with its output latch at 0
// (the scan drives lines low by switching them to output, so the latch must stay 0)
static void probe_release(void) {
    if (probe_wire < 0) return;
    uint g = WIRES[probe_wire].gpio;
    gpio_put(g, 0);
    if (wire_line(probe_wire) < 0) {
        if (leds_enabled) ws2812_program_init(pio, sm, pio_offset, g, 800000.0f);
    } else {
        gpio_set_dir(g, GPIO_IN);
    }
    probe_wire = -1;
}

static bool probe_start(int w) {
    uint g = WIRES[w].gpio;
    int line = wire_line(w);
    const char *net = J1_NET[wire_mj1(w)];
    // Never drive a wire that is tied to GND or to a supply: it would short through the pin driver
    bool grounded = (pintest_stuck_low_mask() & (1u << g)) || (line >= 0 && (stable.idle & (1u << line)));
    if (grounded || (pintest_stuck_high_mask() & (1u << g))) {
        printf("  skipping %s (GPIO%u): it is tied to %s, so it is never driven\n", net, g, grounded ? "GND" : "a supply");
        return false;
    }
    if (line < 0) {  // LED data: blank the LEDs, then take the pin away from the PIO
        fill(0, 0, 0);
        led_show();
        sleep_ms(5);
        pio_sm_set_enabled(pio, sm, false);
        gpio_init(g);
    }
    gpio_set_dir(g, GPIO_OUT);
    probe_wire = w;
    probe_high = true;
    gpio_put(g, 1);
    next_probe = make_timeout_time_ms(PROBE_MS);
    printf("\nprobing %s: GPIO%u = U2 pad %u -> daughter J1 pin %u -> ribbon -> main J1 pin %u. Flips every %d s.\n",
           net, g, WIRES[w].u2pad, WIRES[w].j1, wire_mj1(w), PROBE_MS / 1000);
    probe_print();
    return true;
}

static void probe_next(int from) {  // start probing the first usable wire after `from` (cycling), or leave probe mode
    if (from < 0) from = NUM_WIRES - 1;
    for (int k = 1; k <= (int)NUM_WIRES; k++) {
        if (probe_start((from + k) % (int)NUM_WIRES)) return;
    }
    mode = MODE_KEYS;
}

static void command(int ch, char *report, size_t len) {
    if (mode == MODE_PROBE && ch && strchr("kcrgbwo", ch)) probe_release();
    switch (ch) {
    case 'k':
        mode = MODE_KEYS;
        printf("key test: press every key. LED blue while held, green once passed, red = fault\n");
        print_grid();
        break;
    case 'c':
        mode = MODE_CHASE;
        chase_auto = true;
        chase_pos = 0;
        next_step = make_timeout_time_ms(CHASE_MS);
        printf("LED chase, %d ms per LED. If it stops and everything after stays dark, look at the last lit LED's "
               "DOUT,\nthe link to the next one, and the first dark LED (DIN, VDD, GND, the LED itself). Space "
               "pauses, . and , step.\n",
               CHASE_MS);
        chase_print();
        break;
    case ' ':
        if (mode != MODE_CHASE) break;
        chase_auto = !chase_auto;
        next_step = make_timeout_time_ms(CHASE_MS);
        printf("  chase %s\n", chase_auto ? "running" : "paused");
        break;
    case '.':
    case ',':
        if (mode != MODE_CHASE) break;
        chase_auto = false;
        chase_pos = (chase_pos + (ch == '.' ? 1 : NUM_KEYS - 1)) % NUM_KEYS;
        chase_print();
        break;
    case 'r': case 'g': case 'b': case 'w': case 'o':
        mode = MODE_SOLID;
        solid_r = ch == 'r' || ch == 'w';
        solid_g = ch == 'g' || ch == 'w';
        solid_b = ch == 'b' || ch == 'w';
        printf("all LEDs %s\n", ch == 'r' ? "red" : ch == 'g' ? "green" : ch == 'b' ? "blue" : ch == 'w' ? "white"
                                                                                                         : "off");
        break;
    case '+': case '=': case '-':
        if (ch == '-') bright = bright > 2 ? bright / 2 : 1;
        else bright = bright * 2 > BRIGHT_MAX ? BRIGHT_MAX : bright * 2;
        printf("brightness %u of 255 (max %u)\n", bright, BRIGHT_MAX);
        break;
    case 's':
        print_grid();
        break;
    case 'p':
        print_map();
        break;
    case 't':
        run_pintest(report, len, true);
        break;
    case 'x':
        clear_results();
        printf("key results cleared\n");
        print_grid();
        break;
    case 'h':
        build_map(!map.left);
        build_labels();
        run_pintest(report, len, false);  // re-checks the pins and sets them up for the new map
        clear_results();
        printf("now using the %s-half pin map; LED data on GPIO%u\n", map.left ? "LEFT" : "RIGHT", map.led_gpio);
        print_map();
        break;
    case 'd': {  // wire probe, starting on the LED data wire
        printf("wire probe: meter on DC volts, black lead on GND (J1 pin 9-12), red lead on each point along the wire.\n"
               "The first point that stops flipping is just past the break. n = next wire, k = back to the key test.\n"
               "(The LEDs stay dark and keys aren't scanned while probing.)\n");
        probe_release();
        mode = MODE_PROBE;
        int led_wire = 0;
        for (unsigned w = 0; w < NUM_WIRES; w++)
            if (wire_line(w) < 0) led_wire = w;
        probe_next(led_wire - 1);  // probe_next starts after the wire it is given
        break;
    }
    case 'n': {
        if (mode != MODE_PROBE) break;
        int from = probe_wire;
        probe_release();
        probe_next(from);
        break;
    }
    case '?':
        print_help();
        break;
    default:
        break;
    }
}

int main(void) {
    stdio_init_all();
    for (int c = 0; c < NUM_COLS; c++) {
        for (int r = 0; r < NUM_ROWS; r++) {
            key_col[KEY_AT[c][r]] = c;
            key_row[KEY_AT[c][r]] = r;
        }
    }

    gpio_init(ERGOKB_HAND_PIN);
    gpio_pull_up(ERGOKB_HAND_PIN);  // JP3 bridged to GND = left half
    sleep_ms(1);
    jp3_left = !gpio_get(ERGOKB_HAND_PIN);
    bool map_ok = build_map(jp3_left);
    bool led_pin_ok = map.led_gpio == (map.left ? ERGOKB_LED_DATA_PIN : ERGOKB_LED_DATA_PIN_RIGHT);
    build_labels();
    pintest_set_labels(labels);

    static char report[4096];
    int problems = pintest_run(report, sizeof report);  // first, before any pin is set up for real
    pio_offset = pio_add_program(pio, &ws2812_program);
    setup_pins();

    // Power-on colour check: every die of every LED
    static const uint8_t SEQ[4][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 1}};
    for (int k = 0; k < 4; k++) {
        fill(SEQ[k][0] * bright, SEQ[k][1] * bright, SEQ[k][2] * bright);
        led_show();
        sleep_ms(400);
    }

    bool was_connected = false, quiet = false;
    int dropped = 0;
    absolute_time_t next_scan = get_absolute_time(), next_frame = next_scan, quiet_until = next_scan;
    for (;;) {
        bool connected = stdio_usb_connected();
        if (connected && !was_connected) {
            sleep_ms(100);  // give the terminal a moment to start reading
            printf("\n=== ergokb board test (standalone; not the keyboard firmware) ===\n");
            if (!map_ok || !led_pin_ok) printf("INTERNAL ERROR: pin map tables disagree with boards/ergokb_daughter.h\n");
            printf("\n--- pin test at boot: %s ---\n%s\n", problems ? "PROBLEMS FOUND" : "PASS", report);
            if (problems) printf("(keys held during boot show up as bridges: press t to re-run with all keys up)\n");
            print_map();
            print_help();
            if (mode == MODE_KEYS) print_grid();
            quiet = true;
            dropped = 0;
            quiet_until = make_timeout_time_ms(CONNECT_QUIET_MS);
        }
        was_connected = connected;

        int ch;
        while ((ch = getchar_timeout_us(0)) != PICO_ERROR_TIMEOUT) {
            if (quiet) dropped++;
            else command(ch, report, sizeof report);
        }
        if (quiet && absolute_time_diff_us(quiet_until, get_absolute_time()) >= 0) {
            quiet = false;
            if (dropped)
                printf("(ignored %d characters the terminal sent as it connected: minicom's modem init string; "
                       "start minicom with -o to skip it)\n",
                       dropped);
        }

        if (mode != MODE_PROBE) {  // the probed wire belongs to the probe, so no scanning meanwhile
            snap_t raw;
            scan(&raw);
            if (memcmp(&raw, &last_raw, sizeof raw) == 0) {
                if (same_count < DEBOUNCE_SCANS) same_count++;
            } else {
                last_raw = raw;
                same_count = 0;
            }
            if (same_count == DEBOUNCE_SCANS && memcmp(&raw, &stable, sizeof raw) != 0) {
                process(&stable, &raw);
                stable = raw;
            }
        }

        absolute_time_t now = get_absolute_time();
        if (mode == MODE_CHASE && chase_auto && absolute_time_diff_us(next_step, now) >= 0) {
            next_step = delayed_by_ms(now, CHASE_MS);
            chase_pos = (chase_pos + 1) % NUM_KEYS;
            chase_print();
        }
        if (mode == MODE_PROBE && absolute_time_diff_us(next_probe, now) >= 0) {
            next_probe = delayed_by_ms(now, PROBE_MS);
            probe_high = !probe_high;
            gpio_put(WIRES[probe_wire].gpio, probe_high);
            probe_print();
        }
        if (mode != MODE_PROBE && absolute_time_diff_us(next_frame, now) >= 0) {  // a frame every 20 ms
            next_frame = delayed_by_ms(now, LED_FRAME_MS);
            render();
            led_show();
        }

        next_scan = delayed_by_us(next_scan, SCAN_US);
        if (absolute_time_diff_us(get_absolute_time(), next_scan) < 0) next_scan = get_absolute_time();
        sleep_until(next_scan);
    }
}
