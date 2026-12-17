#include "config.h"

#if USE_MOCK_DRIVERS == 0

// ============================================================================
// Student 3 (Ada): Real Hardware Drivers for Proteus / ATmega328P
//   - 4x3 KEYPAD-PHONE: non-blocking 5 ms scan, 20 ms debounce, press
//     timestamps for cadence, stuck-key detection after 5 s
//   - LM016L 16x2 LCD (4-bit parallel): per-line dirty buffering
//   - 24C04 I2C EEPROM: page-safe writes, ACK polling, NACK -> fault,
//     duplicated auth block with CRC-8, 20-entry audit ring with sequence
//     numbers + CRC-8 (no head pointer stored), internal-EEPROM fallback log
//   - Relay with a hard auto-off timer, non-blocking buzzer
//   - UART: bounded line parser, DUMP / STATUS commands, JSON telemetry,
//     agent command parsing (ACK / ALLOW / OTP / LOCKOUT)
// Enable by setting USE_MOCK_DRIVERS to 0 in config.h.
// ============================================================================

#include <Arduino.h>
#include <Wire.h>
#include <EEPROM.h>
#include <LiquidCrystal.h>
#include <stdlib.h>
#include <string.h>
#include "interfaces.h"
#include "security_hash.h"
#include "fsm.h"

// Set to 1 only for bench testing: lets "!5" on the UART inject keypad key 5.
// Keep 0 for the demo build: a UART that can type PINs is a remote backdoor.
#ifndef DEBUG_SERIAL_KEYS
#define DEBUG_SERIAL_KEYS 0
#endif

// Debug command for test T11: "HANG" on the UART enters while(1) so the 1 s
// watchdog must reset the MCU; the next boot logs WDT_RESET. Left ON in the
// demo hex so T11 can be shown in Proteus with the one hex we hand in.
// Safe to leave on: a reset never opens the door (relay is off at boot) and
// an active lockout survives it (stored in EEPROM). Set to 0 for a product.
#ifndef DEBUG_HANG_CMD
#define DEBUG_HANG_CMD 1
#endif

// ============================================================================
// 24C04 memory map (512 bytes, 16-byte pages, two 256-byte blocks 0x50/0x51)
// ============================================================================
#define EXT_I2C_BASE_ADDR     0x50U
#define EXT_PAGE_SIZE         16U
#define EXT_WRITE_TIMEOUT_US  10000UL  // 24C04 write cycle is 5 ms max
#define EXT_PROBE_PERIOD_MS   500UL    // Idle bus check (detects a cut bus, e.g. I2C_CUT on SCL)
#define EXT_I2C_CLOCK_HZ      100000UL // Standard-mode I2C
#define EXT_WIRE_TIMEOUT_US   3000UL   // Wire timeout: a stuck bus cannot hang the MCU
#define EXT_READ_CHUNK        16U      // Bytes per read (fits the 32-byte Wire buffer)
#define EXT_BLOCK_SIZE        0x100U   // 24C04 = two 256-byte blocks

#define EXT_MAGIC_ADDR        0x000U   // 0xA5 0x5A <layout version>
#define EXT_MAGIC_LEN         3U
#define EXT_MAGIC_0           0xA5U
#define EXT_MAGIC_1           0x5AU
#define EXT_LAYOUT_VERSION    0x02U
#define AUTH_BLOCK_LEN        (sizeof(AuthStorage) + 1U)  // + CRC-8 = 20 B
#define EXT_AUTH_A_ADDR       0x004U   // Copy A: 0x004..0x017
#define EXT_AUTH_B_ADDR       0x018U   // Copy B: 0x018..0x02B
#define EXT_RING_ADDR         0x030U   // 20 x 8 B: 0x030..0x0CF

// Audit record, 8 bytes, aligned so it never crosses a 16-byte page:
//   [0..1] seq (big-endian)  [2..4] uptime seconds (24-bit)
//   [5] event code  [6] detail  [7] CRC-8 over bytes 0..6
#define REC_SIZE              8U
#define SEQ_NONE              0xFFFFU  // Erased slot (all 0xFF)

// Internal AVR EEPROM fallback log (used while the 24C04 is unreachable)
#define INT_MAGIC_ADDR        0x000U
#define INT_MAGIC_VALUE       0xA6U
#define INT_RING_ADDR         0x010U

// Relay hard limit: a little longer than the FSM's own 5 s so the FSM
// normally relocks first; this only fires if the FSM misbehaves (I2).
#define RELAY_HARD_MAX_MS     (DOOR_UNLOCK_DURATION_MS + 100UL)

#define KEY_DEBOUNCE_SCANS    4U       // 4 x 5 ms = 20 ms stable
#define KEY_STUCK_MS          5000UL
#define KEY_FIFO_SLOTS        4U       // Ring buffer: 3 usable slots

#define LCD_COLS              16U      // LM016L 16x2
#define LCD_ROWS              2U

#define UART_RX_LINE_LEN      64U      // Longest accepted line incl. '\0'
#define UART_RX_BUDGET        32U      // Max bytes handled per 10 ms tick

static_assert(sizeof(AuthStorage) == PIN_HASH_LEN + 3U, "AuthStorage must be packed");
static_assert((EXT_RING_ADDR % REC_SIZE) == 0U, "Ring slots must be page-aligned");

// ============================================================================
// State
// ============================================================================
static LiquidCrystal g_lcd(PIN_LCD_RS, PIN_LCD_EN, PIN_LCD_D4, PIN_LCD_D5, PIN_LCD_D6, PIN_LCD_D7);
static char  g_lcd_line[2][17];
static bool  g_lcd_dirty[2];

// Pin and key tables live in flash (ROM_TABLE), read with ROM_BYTE()
static const uint8_t KP_ROWS[KEYPAD_ROWS] ROM_TABLE = {PIN_KP_ROW0, PIN_KP_ROW1, PIN_KP_ROW2, PIN_KP_ROW3};
static const uint8_t KP_COLS[KEYPAD_COLS] ROM_TABLE = {PIN_KP_COL0, PIN_KP_COL1, PIN_KP_COL2};
static const char KP_MAP[KEYPAD_ROWS][KEYPAD_COLS] ROM_TABLE = {
    {'1', '2', '3'},
    {'4', '5', '6'},
    {'7', '8', '9'},
    {'*', '0', '#'}
};
static char     g_kp_raw_last;
static char     g_kp_stable;
static uint8_t  g_kp_count;
static uint32_t g_kp_press_ms;
static bool     g_kp_stuck;
// 4 slots (3 usable): keys are debounced over 20 ms and the FSM pops them
// every 20 ms, so more than one waiting key never happens in practice
static char     g_key_fifo[KEY_FIFO_SLOTS];
static uint32_t g_key_time[KEY_FIFO_SLOTS];
static uint8_t  g_key_head;
static uint8_t  g_key_tail;

static bool     g_relay_open;
static uint32_t g_relay_on_ms;
static bool     g_buzzer_active;
static uint32_t g_buzzer_start_ms;
static uint16_t g_buzzer_dur_ms;

static bool     g_ext_ok;              // 24C04 reachable
static uint32_t g_ext_last_probe_ms;

typedef struct {
    uint8_t  head;                     // Next slot to write
    uint16_t next_seq;
} RingState;
static RingState g_ext_ring;
static RingState g_int_ring;

static char     g_rx_line[UART_RX_LINE_LEN];
static uint8_t  g_rx_len;
static bool     g_rx_discard;          // Overlong / junk line: drop until '\n'
#if DEBUG_SERIAL_KEYS
static bool     g_bang_prefix;
#endif
static AgentDecision g_pending_cmd;
static bool     g_agent_seen;
static uint32_t g_agent_last_rx_ms;

static bool     g_dump_active;
static bool     g_dump_internal;       // Dumping the fallback log
static uint8_t  g_dump_start;
static uint8_t  g_dump_index;          // 0..AUDIT_LOG_CAPACITY
static uint8_t  g_dump_printed;

// ============================================================================
// CRC-8 (poly 0x07, init 0x00) and record packing
// ============================================================================
static uint8_t crc8(const uint8_t* data, uint8_t len) {
    uint8_t crc = 0U;
    for (uint8_t i = 0U; i < len; i++) {
        crc ^= data[i];
        for (uint8_t b = 0U; b < 8U; b++) {
            crc = (crc & 0x80U) ? (uint8_t)((crc << 1) ^ 0x07U) : (uint8_t)(crc << 1);
        }
    }
    return crc;
}

static void rec_pack(uint8_t rec[REC_SIZE], uint16_t seq, uint32_t ts, uint8_t evt, uint8_t detail) {
    if (ts > 0xFFFFFFUL) {
        ts = 0xFFFFFFUL;               // 24-bit seconds = 194 days of uptime
    }
    rec[0] = (uint8_t)(seq >> 8);
    rec[1] = (uint8_t)(seq);
    rec[2] = (uint8_t)(ts >> 16);
    rec[3] = (uint8_t)(ts >> 8);
    rec[4] = (uint8_t)(ts);
    rec[5] = evt;
    rec[6] = detail;
    rec[7] = crc8(rec, REC_SIZE - 1U);
}

static uint16_t rec_seq(const uint8_t rec[REC_SIZE]) {
    return (uint16_t)(((uint16_t)rec[0] << 8) | rec[1]);
}

static bool rec_is_empty(const uint8_t rec[REC_SIZE]) {
    for (uint8_t i = 0U; i < REC_SIZE; i++) {
        if (rec[i] != 0xFFU) {
            return false;
        }
    }
    return true;
}

static bool rec_is_valid(const uint8_t rec[REC_SIZE]) {
    return !rec_is_empty(rec) && rec_seq(rec) != SEQ_NONE &&
           crc8(rec, REC_SIZE - 1U) == rec[7];
}

// Serial-number arithmetic: correct across the 16-bit wrap
static bool seq_newer(uint16_t a, uint16_t b) {
    return (int16_t)(a - b) > 0;
}

static uint16_t seq_next(uint16_t s) {
    s++;
    if (s == SEQ_NONE || s == 0U) {
        s = 1U;
    }
    return s;
}

// ============================================================================
// 24C04 low-level I/O (page-safe, ACK polling, NACK -> fault)
// ============================================================================
static void int_append(const uint8_t rec[REC_SIZE]);

static uint8_t ext_dev(uint16_t addr) {
    return (uint8_t)(EXT_I2C_BASE_ADDR | ((addr >> 8) & 0x01U)); // Block bit
}

static void ext_mark_fault(void) {
    if (!g_ext_ok) {
        return;
    }
    g_ext_ok = false;
    // EEPROM_FAULT goes to the internal fallback log (roadmap T7)
    uint8_t rec[REC_SIZE];
    rec_pack(rec, g_int_ring.next_seq, millis() / 1000UL, EVT_HW_FAULT_I2C, 0U);
    int_append(rec);
}

static bool ext_ack(uint8_t dev) {
    Wire.beginTransmission(dev);
    return Wire.endTransmission() == 0U;
}

// The 24C04 NACKs its address during the ~5 ms internal write cycle.
// Bounded busy-wait (10 ms max), well inside the watchdog window.
static bool ext_wait_ready(uint8_t dev) {
    uint32_t t0 = micros();
    do {
        if (ext_ack(dev)) {
            return true;
        }
    } while ((uint32_t)(micros() - t0) < EXT_WRITE_TIMEOUT_US);
    return false;
}

static bool ext_write(uint16_t addr, const uint8_t* data, uint8_t len) {
    while (len > 0U) {
        if (!g_ext_ok) {
            return false;
        }
        // Never cross a 16-byte page: the chip would wrap to the page start
        uint8_t room = (uint8_t)(EXT_PAGE_SIZE - (addr % EXT_PAGE_SIZE));
        uint8_t n = (len < room) ? len : room;
        uint8_t dev = ext_dev(addr);

        Wire.beginTransmission(dev);
        Wire.write((uint8_t)(addr & 0xFFU));
        for (uint8_t i = 0U; i < n; i++) {
            Wire.write(data[i]);
        }
        if (Wire.endTransmission() != 0U || !ext_wait_ready(dev)) {
            ext_mark_fault();
            return false;
        }
        addr = (uint16_t)(addr + n);
        data += n;
        len = (uint8_t)(len - n);
    }
    return true;
}

static bool ext_read(uint16_t addr, uint8_t* out, uint8_t len) {
    while (len > 0U) {
        if (!g_ext_ok) {
            return false;
        }
        // Stay inside one 256-byte block and inside the 32-byte Wire buffer
        uint16_t block_room = (uint16_t)(EXT_BLOCK_SIZE - (addr & 0xFFU));
        uint8_t n = (len < EXT_READ_CHUNK) ? len : EXT_READ_CHUNK;
        if (n > block_room) {
            n = (uint8_t)block_room;
        }
        uint8_t dev = ext_dev(addr);

        Wire.beginTransmission(dev);
        Wire.write((uint8_t)(addr & 0xFFU));
        if (Wire.endTransmission(false) != 0U ||
            Wire.requestFrom(dev, n) != n) {
            ext_mark_fault();
            return false;
        }
        for (uint8_t i = 0U; i < n; i++) {
            out[i] = (uint8_t)Wire.read();
        }
        addr = (uint16_t)(addr + n);
        out += n;
        len = (uint8_t)(len - n);
    }
    return true;
}

// ============================================================================
// Audit ring buffers (external 24C04 + internal fallback)
// ============================================================================
static bool ext_read_slot(uint8_t slot, uint8_t rec[REC_SIZE]) {
    return ext_read((uint16_t)(EXT_RING_ADDR + (uint16_t)slot * REC_SIZE), rec, REC_SIZE);
}

static bool int_read_slot(uint8_t slot, uint8_t rec[REC_SIZE]) {
    uint16_t base = (uint16_t)(INT_RING_ADDR + (uint16_t)slot * REC_SIZE);
    for (uint8_t i = 0U; i < REC_SIZE; i++) {
        rec[i] = EEPROM.read(base + i);
    }
    return true;
}

typedef bool (*SlotReader)(uint8_t slot, uint8_t rec[REC_SIZE]);

// No head pointer is stored: the newest valid record (highest seq) is found
// at boot. A record torn by a power loss fails its CRC and is skipped.
static void ring_rebuild(RingState* ring, SlotReader read_slot) {
    bool     found = false;
    uint16_t newest_seq = 0U;
    uint8_t  newest_slot = 0U;
    uint8_t  rec[REC_SIZE];

    for (uint8_t slot = 0U; slot < AUDIT_LOG_CAPACITY; slot++) {
        if (!read_slot(slot, rec)) {
            break;                      // Bus fault: keep defaults below
        }
        if (!rec_is_valid(rec)) {
            continue;
        }
        uint16_t s = rec_seq(rec);
        if (!found || seq_newer(s, newest_seq)) {
            found = true;
            newest_seq = s;
            newest_slot = slot;
        }
    }

    if (found) {
        ring->head = (uint8_t)((newest_slot + 1U) % AUDIT_LOG_CAPACITY);
        ring->next_seq = seq_next(newest_seq);
    } else {
        ring->head = 0U;
        ring->next_seq = 1U;
    }
}

static void int_append(const uint8_t rec_in[REC_SIZE]) {
    uint8_t rec[REC_SIZE];
    // Re-stamp with the fallback ring's own sequence number
    rec_pack(rec, g_int_ring.next_seq,
             ((uint32_t)rec_in[2] << 16) | ((uint32_t)rec_in[3] << 8) | rec_in[4],
             rec_in[5], rec_in[6]);
    uint16_t base = (uint16_t)(INT_RING_ADDR + (uint16_t)g_int_ring.head * REC_SIZE);
    for (uint8_t i = 0U; i < REC_SIZE; i++) {
        EEPROM.update(base + i, rec[i]);
    }
    g_int_ring.head = (uint8_t)((g_int_ring.head + 1U) % AUDIT_LOG_CAPACITY);
    g_int_ring.next_seq = seq_next(g_int_ring.next_seq);
}

static void int_format_if_needed(void) {
    if (EEPROM.read(INT_MAGIC_ADDR) == INT_MAGIC_VALUE) {
        return;
    }
    for (uint16_t i = 0U; i < (uint16_t)AUDIT_LOG_CAPACITY * REC_SIZE; i++) {
        EEPROM.update(INT_RING_ADDR + i, 0xFFU);
    }
    EEPROM.update(INT_MAGIC_ADDR, INT_MAGIC_VALUE);
}

// ============================================================================
// Auth block: two copies, each with CRC-8. Copy A is written first, then B,
// so a power loss can corrupt at most one of them.
// ============================================================================
static bool auth_read_copy(uint16_t addr, AuthStorage* out) {
    uint8_t buf[AUTH_BLOCK_LEN];
    if (!ext_read(addr, buf, (uint8_t)AUTH_BLOCK_LEN)) {
        return false;
    }
    if (crc8(buf, (uint8_t)sizeof(AuthStorage)) != buf[sizeof(AuthStorage)]) {
        return false;
    }
    memcpy(out, buf, sizeof(AuthStorage));
    return true;
}

static bool auth_write_copy(uint16_t addr, const AuthStorage* auth) {
    uint8_t buf[AUTH_BLOCK_LEN];
    memcpy(buf, auth, sizeof(AuthStorage));
    buf[sizeof(AuthStorage)] = crc8(buf, (uint8_t)sizeof(AuthStorage));
    return ext_write(addr, buf, (uint8_t)AUTH_BLOCK_LEN);
}

static void ext_format_if_needed(void) {
    uint8_t magic[EXT_MAGIC_LEN];
    if (!ext_read(EXT_MAGIC_ADDR, magic, EXT_MAGIC_LEN)) {
        return;
    }
    if (magic[0] == EXT_MAGIC_0 && magic[1] == EXT_MAGIC_1 && magic[2] == EXT_LAYOUT_VERSION) {
        return;
    }

    // Fresh chip (or old layout): factory PIN, no lockout, empty ring
    AuthStorage init_auth;
    memset(&init_auth, 0, sizeof(init_auth));
    security_hash_pin(DEFAULT_FACTORY_PIN, (uint8_t)strlen(DEFAULT_FACTORY_PIN),
                      SYSTEM_HASH_SALT, init_auth.pin_hash);
    if (!auth_write_copy(EXT_AUTH_A_ADDR, &init_auth) ||
        !auth_write_copy(EXT_AUTH_B_ADDR, &init_auth)) {
        return;
    }

    uint8_t erased[EXT_PAGE_SIZE];
    memset(erased, 0xFF, sizeof(erased));
    for (uint16_t off = 0U; off < (uint16_t)AUDIT_LOG_CAPACITY * REC_SIZE; off += EXT_PAGE_SIZE) {
        if (!ext_write((uint16_t)(EXT_RING_ADDR + off), erased, EXT_PAGE_SIZE)) {
            return;
        }
    }

    // Magic last: an interrupted format is simply redone on the next boot
    uint8_t new_magic[EXT_MAGIC_LEN] = {EXT_MAGIC_0, EXT_MAGIC_1, EXT_LAYOUT_VERSION};
    ext_write(EXT_MAGIC_ADDR, new_magic, EXT_MAGIC_LEN);
}

// ============================================================================
// Init
// ============================================================================
void drivers_init(void) {
    // Reset all driver state (also lets the PC test harness re-run boot)
    memset(g_lcd_line, 0, sizeof(g_lcd_line));
    g_lcd_dirty[0] = g_lcd_dirty[1] = true;
    g_kp_raw_last = g_kp_stable = '\0';
    g_kp_count = 0U;
    g_kp_stuck = false;
    g_key_head = g_key_tail = 0U;
    g_relay_open = false;
    g_buzzer_active = false;
    g_rx_len = 0U;
    g_rx_discard = false;
#if DEBUG_SERIAL_KEYS
    g_bang_prefix = false;
#endif
    g_pending_cmd.type = AGENT_CMD_NONE;
    g_agent_seen = false;
    g_dump_active = false;

    Serial.begin(9600);

    pinMode(PIN_DOOR_RELAY, OUTPUT);
    digitalWrite(PIN_DOOR_RELAY, LOW);
    pinMode(PIN_BUZZER, OUTPUT);
    digitalWrite(PIN_BUZZER, LOW);

    for (uint8_t r = 0U; r < KEYPAD_ROWS; r++) {
        pinMode(ROM_BYTE(&KP_ROWS[r]), INPUT);     // Hi-Z when not scanned
    }
    for (uint8_t c = 0U; c < KEYPAD_COLS; c++) {
        pinMode(ROM_BYTE(&KP_COLS[c]), INPUT_PULLUP);
    }

    g_lcd.begin(LCD_COLS, LCD_ROWS);
    g_lcd.clear();

    // Internal fallback log
    int_format_if_needed();
    ring_rebuild(&g_int_ring, int_read_slot);

    // External 24C04 on I2C
    Wire.begin();
    Wire.setClock(EXT_I2C_CLOCK_HZ);
#if defined(WIRE_HAS_TIMEOUT)
    Wire.setWireTimeout(EXT_WIRE_TIMEOUT_US, true);
#endif
    g_ext_ok = true;
    g_ext_last_probe_ms = millis();
    if (!ext_ack(EXT_I2C_BASE_ADDR)) {
        ext_mark_fault();
    }
    ext_format_if_needed();
    ring_rebuild(&g_ext_ring, ext_read_slot);

    Serial.println(F("{\"type\":\"BOOT\",\"fw\":\"P8_HW_v1\"}"));
}

// ============================================================================
// Keypad (4x3, one row driven LOW at a time, columns pulled up)
// ============================================================================
static void push_key(char k, uint32_t t_ms) {
    uint8_t next = (uint8_t)((g_key_head + 1U) % sizeof(g_key_fifo));
    if (next != g_key_tail) {           // FIFO full: drop the key
        g_key_fifo[g_key_head] = k;
        g_key_time[g_key_head] = t_ms;
        g_key_head = next;
    }
}

static char scan_matrix_once(void) {
    char detected = '\0';
    for (uint8_t r = 0U; r < KEYPAD_ROWS && detected == '\0'; r++) {
        pinMode(ROM_BYTE(&KP_ROWS[r]), OUTPUT);
        digitalWrite(ROM_BYTE(&KP_ROWS[r]), LOW);
        for (uint8_t c = 0U; c < KEYPAD_COLS; c++) {
            if (digitalRead(ROM_BYTE(&KP_COLS[c])) == LOW) {
                detected = (char)ROM_BYTE(&KP_MAP[r][c]);
                break;
            }
        }
        pinMode(ROM_BYTE(&KP_ROWS[r]), INPUT);     // Back to Hi-Z: no row-to-row short
    }
    return detected;
}

void keypad_scan_task(uint32_t now_ms) {
    char raw = scan_matrix_once();

    if (raw != g_kp_raw_last) {         // Changed: restart the debounce count
        g_kp_raw_last = raw;
        g_kp_count = 0U;
        return;
    }
    if (g_kp_count < KEY_DEBOUNCE_SCANS) {
        g_kp_count++;
    }

    if (g_kp_count == KEY_DEBOUNCE_SCANS && raw != g_kp_stable) {
        g_kp_stable = raw;
        if (raw != '\0') {
            // Press edge only: holding a key never repeats it
            g_kp_press_ms = now_ms;
            push_key(raw, now_ms);
        } else if (g_kp_stuck) {
            g_kp_stuck = false;
            uart_send_event_notice(FS("KEY_RELEASED"), 0);
        }
    }

    if (g_kp_stable != '\0' && !g_kp_stuck &&
        (now_ms - g_kp_press_ms) >= KEY_STUCK_MS) {
        g_kp_stuck = true;
        uart_send_event_notice(FS("KEY_STUCK"), (int32_t)g_kp_stable);
    }
}

char keypad_pop_key_timed(uint32_t* press_ms) {
    if (g_key_head == g_key_tail) {
        return '\0';
    }
    char k = g_key_fifo[g_key_tail];
    if (press_ms != NULL) {
        *press_ms = g_key_time[g_key_tail];
    }
    g_key_tail = (uint8_t)((g_key_tail + 1U) % sizeof(g_key_fifo));
    return k;
}

char keypad_pop_key(void) {
    return keypad_pop_key_timed(NULL);
}

// ============================================================================
// Actuators
// ============================================================================
void door_relay_set(bool unlocked) {
    if (unlocked) {
        g_relay_on_ms = millis();       // Every call re-arms the hard timer
    }
    g_relay_open = unlocked;
    digitalWrite(PIN_DOOR_RELAY, unlocked ? HIGH : LOW);
}

bool door_relay_is_open(void) {
    return g_relay_open;
}

void buzzer_beep(uint16_t duration_ms, uint32_t now_ms) {
    g_buzzer_active   = true;
    g_buzzer_start_ms = now_ms;
    g_buzzer_dur_ms   = duration_ms;
    digitalWrite(PIN_BUZZER, HIGH);
}

void actuator_update_task(uint32_t now_ms) {
    if (g_buzzer_active && (now_ms - g_buzzer_start_ms) >= g_buzzer_dur_ms) {
        g_buzzer_active = false;
        digitalWrite(PIN_BUZZER, LOW);
    }

    // Independent safety net for invariant I2 (relay on at most ~5 s)
    if (g_relay_open && (now_ms - g_relay_on_ms) >= RELAY_HARD_MAX_MS) {
        door_relay_set(false);
        uart_send_event_notice(FS("RELAY_HARD_CUTOFF"), 1);
    }
}

// ============================================================================
// 16x2 LCD: only lines whose text changed are rewritten
// ============================================================================
static void copy_padded_16(char* dst, const char* src) {
    uint8_t i = 0U;
    while (src[i] != '\0' && i < 16U) {
        dst[i] = src[i];
        i++;
    }
    while (i < 16U) {
        dst[i++] = ' ';
    }
    dst[16] = '\0';
}

void lcd_set_lines(const char* line1, const char* line2) {
    const char* src[2] = {line1, line2};
    for (uint8_t row = 0U; row < 2U; row++) {
        char padded[17];
        copy_padded_16(padded, src[row]);
        if (memcmp(g_lcd_line[row], padded, 16) != 0) {
            memcpy(g_lcd_line[row], padded, 17);
            g_lcd_dirty[row] = true;
        }
    }
}

#ifdef __AVR__
// Flash-string variants: copy the fixed text out of flash, then reuse the
// RAM version (only a 17-byte stack buffer per line, no permanent SRAM)
void lcd_set_lines(fstr_t line1, const char* line2) {
    char l1[17];
    strncpy_P(l1, FS_PTR(line1), 16);
    l1[16] = '\0';
    lcd_set_lines(l1, line2);
}

void lcd_set_lines(fstr_t line1, fstr_t line2) {
    char l2[17];
    strncpy_P(l2, FS_PTR(line2), 16);
    l2[16] = '\0';
    lcd_set_lines(line1, l2);
}
#endif

void lcd_refresh_task(void) {
    for (uint8_t row = 0U; row < 2U; row++) {
        if (g_lcd_dirty[row]) {
            g_lcd_dirty[row] = false;
            g_lcd.setCursor(0, row);
            g_lcd.print(g_lcd_line[row]);
        }
    }
}

// ============================================================================
// EEPROM API used by the FSM
// ============================================================================
static void uart_send_log(uint16_t seq, uint32_t ts, uint8_t evt, uint8_t detail, bool external);

bool eeprom_is_healthy(void) {
    uint32_t now = millis();
    // Periodic ACK probe so a cut bus is noticed even when nothing is written
    if (g_ext_ok && (now - g_ext_last_probe_ms) >= EXT_PROBE_PERIOD_MS) {
        g_ext_last_probe_ms = now;
        if (!ext_ack(EXT_I2C_BASE_ADDR)) {
            ext_mark_fault();
        }
    }
    return g_ext_ok;
}

// Recovered only if the chip answers AND a valid auth copy can be read:
// a corrupt chip stays in SAFE_FAULT (door locked) instead of looping.
bool eeprom_probe_recovery(void) {
    bool bus_was_down = !g_ext_ok;
    if (bus_was_down) {
        if (!ext_ack(EXT_I2C_BASE_ADDR)) {
            return false;
        }
        g_ext_ok = true;
    }

    AuthStorage tmp;
    bool auth_ok = auth_read_copy(EXT_AUTH_A_ADDR, &tmp) || auth_read_copy(EXT_AUTH_B_ADDR, &tmp);
    security_zero_memory(&tmp, (uint8_t)sizeof(tmp));
    if (!auth_ok) {
        if (bus_was_down) {
            g_ext_ok = false;
        }
        return false;                   // Stay in SAFE_FAULT, door locked
    }

    if (bus_was_down) {
        g_ext_last_probe_ms = millis();
        ring_rebuild(&g_ext_ring, ext_read_slot);
    }
    return true;
}

bool eeprom_load_auth(AuthStorage* out_auth) {
    if (!g_ext_ok) {
        return false;
    }
    if (auth_read_copy(EXT_AUTH_A_ADDR, out_auth)) {
        return true;
    }
    if (auth_read_copy(EXT_AUTH_B_ADDR, out_auth)) {
        auth_write_copy(EXT_AUTH_A_ADDR, out_auth);  // Repair copy A
        return true;
    }
    return false;                       // Both copies bad -> fail-safe
}

bool eeprom_save_auth(const AuthStorage* auth) {
    if (!g_ext_ok) {
        return false;
    }
    return auth_write_copy(EXT_AUTH_A_ADDR, auth) &&
           auth_write_copy(EXT_AUTH_B_ADDR, auth);
}

bool eeprom_append_audit(AuditEventType evt, uint8_t detail, uint32_t uptime_s) {
    uint8_t rec[REC_SIZE];

    if (g_ext_ok) {
        uint16_t seq = g_ext_ring.next_seq;
        rec_pack(rec, seq, uptime_s, (uint8_t)evt, detail);
        uint16_t addr = (uint16_t)(EXT_RING_ADDR + (uint16_t)g_ext_ring.head * REC_SIZE);
        if (ext_write(addr, rec, REC_SIZE)) {
            g_ext_ring.head = (uint8_t)((g_ext_ring.head + 1U) % AUDIT_LOG_CAPACITY);
            g_ext_ring.next_seq = seq_next(seq);
            uart_send_log(seq, uptime_s, (uint8_t)evt, detail, true);
            return true;
        }
    }

    // 24C04 down: keep the event in the internal EEPROM fallback log
    uint16_t int_seq = g_int_ring.next_seq;
    rec_pack(rec, int_seq, uptime_s, (uint8_t)evt, detail);
    int_append(rec);
    uart_send_log(int_seq, uptime_s, (uint8_t)evt, detail, false);
    return false;
}

// ============================================================================
// UART: labels, DUMP, STATUS, agent commands, JSON output
// ============================================================================
NO_SWITCH_TABLE static fstr_t audit_event_label(uint8_t code) {
    switch (code) {
        case EVT_SYSTEM_BOOT:        return FS("BOOT");
        case EVT_ACCESS_GRANTED:     return FS("GRANT");
        case EVT_PIN_WRONG:          return FS("DENY");
        case EVT_LOCKOUT_START:      return FS("LOCKOUT_START");
        case EVT_LOCKOUT_END:        return FS("LOCKOUT_END");
        case EVT_OTP_CHALLENGE:      return FS("OTP_CHALLENGE");
        case EVT_OTP_GRANTED:        return FS("OTP_PASS");
        case EVT_OTP_FAILED:         return FS("OTP_FAIL");
        case EVT_AGENT_OFFLINE:      return FS("AGENT_OFFLINE");
        case EVT_AGENT_FORCE_LOCK:   return FS("AGENT_LOCK");
        case EVT_HW_FAULT_I2C:       return FS("EEPROM_FAULT");
        case EVT_HW_RECOVERED:       return FS("EEPROM_RECOVERED");
        case EVT_EMERGENCY_EXIT:     return FS("EMERGENCY_EXIT");
        case EVT_AGENT_ONLINE:       return FS("AGENT_ONLINE");
        case EVT_WDT_RESET:          return FS("WDT_RESET");
        default:                     return FS("UNKNOWN");
    }
}

static void uart_send_log(uint16_t seq, uint32_t ts, uint8_t evt, uint8_t detail, bool external) {
    Serial.print(F("{\"type\":\"LOG\",\"seq\":"));
    Serial.print(seq);
    Serial.print(F(",\"t\":"));
    Serial.print(ts);
    Serial.print(F(",\"evt\":\""));
    Serial.print(audit_event_label(evt));
    Serial.print(F("\",\"det\":"));
    Serial.print(detail);
    Serial.print(F(",\"mem\":\""));
    Serial.print(external ? F("EXT") : F("INT"));
    Serial.println(F("\"}"));
}

static void start_nonblocking_dump(void) {
    g_dump_internal = !g_ext_ok;
    g_dump_start    = g_dump_internal ? g_int_ring.head : g_ext_ring.head; // oldest slot
    g_dump_index    = 0U;
    g_dump_printed  = 0U;
    g_dump_active   = true;

    Serial.print(F("--- AUDIT LOG DUMP ("));
    Serial.print(g_dump_internal ? F("INTERNAL FALLBACK, 24C04 FAULT") : F("24C04"));
    Serial.println(F(") oldest first ---"));
}

// One slot per 10 ms UART tick: DUMP never blocks the FSM or the watchdog
static void step_nonblocking_dump(void) {
    if (!g_dump_active) {
        return;
    }
    if (g_dump_index >= AUDIT_LOG_CAPACITY) {
        Serial.print(F("--- END DUMP ("));
        Serial.print(g_dump_printed);
        Serial.println(F(" records) ---"));
        g_dump_active = false;
        return;
    }

    uint8_t slot = (uint8_t)((g_dump_start + g_dump_index) % AUDIT_LOG_CAPACITY);
    g_dump_index++;

    uint8_t rec[REC_SIZE];
    bool ok = g_dump_internal ? int_read_slot(slot, rec) : ext_read_slot(slot, rec);
    if (!ok) {
        Serial.println(F("--- DUMP ABORTED: EEPROM FAULT ---"));
        g_dump_active = false;
        return;
    }
    if (rec_is_empty(rec)) {
        return;                         // Unused slot: print nothing
    }

    g_dump_printed++;
    Serial.print('#');
    Serial.print(g_dump_printed);
    Serial.print(F(" seq="));
    Serial.print(rec_seq(rec));
    if (!rec_is_valid(rec)) {
        Serial.println(F(" [CRC ERR] record skipped"));
        return;
    }
    Serial.print(F(" t="));
    Serial.print(((uint32_t)rec[2] << 16) | ((uint32_t)rec[3] << 8) | rec[4]);
    Serial.print(F("s evt="));
    Serial.print(audit_event_label(rec[5]));
    Serial.print(F(" det="));
    Serial.println(rec[6]);
}

// ============================================================================
// Stack high-water mark ("stack painting")
//   At boot, before main(), all free SRAM between the globals and the stack
//   is filled with STACK_PAINT. The stack grows down into it and overwrites
//   the pattern. Counting the untouched bytes from the bottom up gives the
//   smallest amount of free RAM there has ever been since reset. STATUS
//   reports it as "stack_min_free" (bytes). No malloc is used anywhere.
// ============================================================================
#ifdef __AVR__
#define STACK_PAINT 0xC5U
extern uint8_t __heap_start;   // Linker symbol: first byte after the globals

// Runs in .init3: after the stack pointer and r1 are set up (.init2), before
// .data/.bss are initialised (.init4). It only touches free RAM, so it does
// not disturb MCUSR (Ata's watchdog-reset check) and takes ~0.3 ms.
void stack_paint_init(void) __attribute__((naked, used, section(".init3")));
void stack_paint_init(void) {
    uint8_t* p = &__heap_start;
    while (p <= (uint8_t*)RAMEND) {
        *p++ = STACK_PAINT;
    }
}

static uint16_t stack_min_free_bytes(void) {
    const uint8_t* p = &__heap_start;
    uint16_t n = 0U;
    while (p <= (const uint8_t*)RAMEND && *p == STACK_PAINT) {
        p++;
        n++;
    }
    return n;
}
#endif

static void send_status(void) {
    Serial.print(F("{\"type\":\"STATUS\",\"st\":\""));
    Serial.print(fsm_get_state_name(fsm_get_state()));
    Serial.print(F("\",\"tier\":"));
    Serial.print(fsm_get_lockout_tier());
    Serial.print(F(",\"agent\":"));
    Serial.print(uart_agent_online(millis()) ? 1 : 0);
    Serial.print(F(",\"eeprom\":\""));
    Serial.print(g_ext_ok ? F("24C04") : F("FAULT"));
#ifdef __AVR__
    Serial.print(F("\",\"stack_min_free\":"));
    Serial.print(stack_min_free_bytes());
    Serial.println('}');
#else
    Serial.println(F("\"}"));
#endif
}

// Copies exactly OTP_LEN digits that follow "code": (or "otp":)
static bool parse_otp_code(const char* line, char out[OTP_LEN + 1]) {
    const char* p = STRSTR_FS(line, "\"code\"");
    if (p == NULL) {
        p = STRSTR_FS(line, "\"otp\"");
    }
    if (p == NULL || (p = strchr(p, ':')) == NULL) {
        return false;
    }
    while (*p != '\0' && (*p < '0' || *p > '9')) {
        p++;
    }
    for (uint8_t i = 0U; i < OTP_LEN; i++) {
        if (p[i] < '0' || p[i] > '9') {
            return false;
        }
        out[i] = p[i];
    }
    out[OTP_LEN] = '\0';
    return true;
}

static void handle_rx_line(const char* line, uint32_t now_ms) {
    if (STRCMP_FS(line, "DUMP") == 0) {
        start_nonblocking_dump();
        return;
    }
    if (STRCMP_FS(line, "STATUS") == 0) {
        send_status();
        return;
    }
#if DEBUG_HANG_CMD
    if (STRCMP_FS(line, "HANG") == 0) {
        Serial.println(F("{\"type\":\"EVENT\",\"evt\":\"HANG\",\"val\":1}"));
        Serial.flush();                 // Let the notice leave before freezing
        safety_wdt_arm_for_hang();      // Proteus demo hex: arm the 1 s WDT now
        for (;;) { }                    // No wdt_reset(): watchdog fires in 1 s
    }
#endif
    if (line[0] != '{' || STRSTR_FS(line, "\"cmd\"") == NULL) {
        return;                         // Unknown text: ignored
    }

    // Any JSON command proves the agent is alive
    g_agent_seen = true;
    g_agent_last_rx_ms = now_ms;

    if (STRSTR_FS(line, "\"ACK\"") != NULL) {
        return;                         // Heartbeat reply only, not a decision
    }
    if (STRSTR_FS(line, "\"ALLOW\"") != NULL) {
        g_pending_cmd.type = AGENT_CMD_ALLOW;
        return;
    }
    if (STRSTR_FS(line, "\"OTP\"") != NULL) {
        if (parse_otp_code(line, g_pending_cmd.otp_code)) {
            g_pending_cmd.type = AGENT_CMD_OTP;
        }
        return;
    }
    if (STRSTR_FS(line, "\"LOCKOUT\"") != NULL) {
        uint16_t sec = (uint16_t)BASE_LOCKOUT_SEC;
        const char* p = STRSTR_FS(line, "\"sec\"");
        if (p != NULL && (p = strchr(p, ':')) != NULL) {
            long parsed = atol(p + 1);
            if (parsed > 0L && parsed <= (long)MAX_LOCKOUT_SEC) {
                sec = (uint16_t)parsed;
            }
        }
        g_pending_cmd.lockout_sec = sec;
        g_pending_cmd.type = AGENT_CMD_LOCKOUT;
    }
}

void uart_poll_task(uint32_t now_ms) {
    // At most UART_RX_BUDGET bytes per 10 ms tick (9600 baud delivers ~10): non-blocking
    uint8_t budget = UART_RX_BUDGET;
    while (Serial.available() > 0 && budget > 0U) {
        budget--;
        char c = (char)Serial.read();

#if DEBUG_SERIAL_KEYS
        if (g_bang_prefix) {
            g_bang_prefix = false;
            if ((c >= '0' && c <= '9') || c == '*' || c == '#') {
                push_key(c, now_ms);
            }
            continue;
        }
        if (c == '!' && g_rx_len == 0U) {
            g_bang_prefix = true;
            continue;
        }
#endif

        if (c == '\n' || c == '\r') {
            if (!g_rx_discard && g_rx_len > 0U) {
                g_rx_line[g_rx_len] = '\0';
                handle_rx_line(g_rx_line, now_ms);
            }
            g_rx_len = 0U;
            g_rx_discard = false;
        } else if (g_rx_discard) {
            // Dropping the rest of a bad line
        } else if (c < 0x20 || c > 0x7E || g_rx_len >= (sizeof(g_rx_line) - 1U)) {
            g_rx_discard = true;        // Binary junk or overlong line
        } else {
            g_rx_line[g_rx_len++] = c;
        }
    }

    step_nonblocking_dump();
}

void uart_send_auth_telemetry(const uint16_t* dt_ms,
                              uint8_t dt_count,
                              uint8_t pin_len,
                              uint8_t fail_count,
                              uint8_t lockout_tier) {
    Serial.print(F("{\"type\":\"AUTH_REQ\",\"len\":"));
    Serial.print(pin_len);
    Serial.print(F(",\"fails\":"));
    Serial.print(fail_count);
    Serial.print(F(",\"tier\":"));
    Serial.print(lockout_tier);
    Serial.print(F(",\"dt\":["));
    for (uint8_t i = 0U; i < dt_count; i++) {
        if (i > 0U) {
            Serial.print(',');
        }
        Serial.print(dt_ms[i]);
    }
    Serial.println(F("]}"));
}

void uart_send_event_notice(fstr_t event_name, int32_t value) {
    Serial.print(F("{\"type\":\"EVENT\",\"evt\":\""));
    Serial.print(event_name);
    Serial.print(F("\",\"val\":"));
    Serial.print(value);
    Serial.println('}');
}

void uart_send_heartbeat(fstr_t state_name, uint8_t lockout_tier) {
    Serial.print(F("{\"type\":\"HB\",\"st\":\""));
    Serial.print(state_name);
    Serial.print(F("\",\"tier\":"));
    Serial.print(lockout_tier);
    Serial.println('}');
}

bool uart_agent_online(uint32_t now_ms) {
    return g_agent_seen && ((now_ms - g_agent_last_rx_ms) < AGENT_OFFLINE_TIMEOUT_MS);
}

bool uart_pop_agent_decision(AgentDecision* out_decision) {
    if (g_pending_cmd.type == AGENT_CMD_NONE) {
        return false;
    }
    *out_decision = g_pending_cmd;
    g_pending_cmd.type = AGENT_CMD_NONE;
    return true;
}

void uart_clear_pending_decision(void) {
    g_pending_cmd.type = AGENT_CMD_NONE;
}

#endif // USE_MOCK_DRIVERS == 0
