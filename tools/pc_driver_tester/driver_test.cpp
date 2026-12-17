// ============================================================================
// PC test harness for Student 3's real drivers (firmware/.../drivers_hw.cpp)
// Compiles the real driver code against fake Arduino/Wire/EEPROM/LCD headers
// (tools/pc_driver_tester/fakes) that simulate a 24C04, the 4x3 keypad and
// the UART. Exit code 0 = all checks passed.
// ============================================================================

#include "Arduino.h"
#include "Wire.h"
#include "EEPROM.h"
#include "LiquidCrystal.h"

#include <string.h>
#include <string>
#include <vector>

#include "config.h"
#include "interfaces.h"
#include "security_hash.h"

// ============================================================================
// Fake hardware implementation
// ============================================================================
uint64_t   fake_time_us = 0;
uint8_t    fake_pin_mode[32];
uint8_t    fake_pin_level[32];
int        fake_key_row = -1;
int        fake_key_col = -1;
FakeSerial Serial;
FakeEEPROM EEPROM;
FakeWire   Wire;
char       fake_lcd[2][17];
int        fake_lcd_prints = 0;

uint8_t fake_24c04[512];
bool    fake_bus_cut = false;
int     fake_page_cross_writes = 0;
int     fake_write_ops = 0;

unsigned long micros(void) { fake_time_us += 20; return (unsigned long)fake_time_us; }
unsigned long millis(void) { fake_time_us += 20; return (unsigned long)(fake_time_us / 1000ULL); }

void pinMode(uint8_t pin, uint8_t mode) { fake_pin_mode[pin & 31] = mode; }
void digitalWrite(uint8_t pin, uint8_t val) { fake_pin_level[pin & 31] = val; }
int digitalRead(uint8_t pin) {
    // Columns D8..D10 read LOW only while the pressed key's row is driven LOW
    if (pin >= PIN_KP_COL0 && pin <= PIN_KP_COL2 && fake_key_row >= 0 &&
        fake_key_col == (int)(pin - PIN_KP_COL0)) {
        uint8_t row_pin = (uint8_t)(PIN_KP_ROW0 + fake_key_row);
        if (fake_pin_mode[row_pin] == OUTPUT && fake_pin_level[row_pin] == LOW) {
            return LOW;
        }
    }
    return HIGH;
}

// ---- Simulated 24C04 on the I2C bus ----------------------------------------
static uint8_t  s_tx_addr;
static uint8_t  s_tx[64];
static int      s_tx_len;
static uint16_t s_ptr;
static uint64_t s_busy_until_us;
static uint8_t  s_rx[64];
static int      s_rx_len, s_rx_pos;

static bool chip_answers(uint8_t addr) {
    return !fake_bus_cut && (addr == 0x50 || addr == 0x51) && fake_time_us >= s_busy_until_us;
}
void FakeWire::beginTransmission(uint8_t addr) { s_tx_addr = addr; s_tx_len = 0; }
uint8_t FakeWire::write(uint8_t b) { if (s_tx_len < 64) s_tx[s_tx_len++] = b; return 1; }
uint8_t FakeWire::endTransmission(bool) {
    if (!chip_answers(s_tx_addr)) return 2;          // Address NACK
    if (s_tx_len == 0) return 0;                     // ACK poll only
    s_ptr = (uint16_t)(((s_tx_addr & 1) << 8) | s_tx[0]);
    int n = s_tx_len - 1;
    if (n > 0) {
        // Real 24C04 behaviour: the address wraps inside the 16-byte page
        if ((s_ptr % 16) + n > 16) fake_page_cross_writes++;
        for (int i = 0; i < n; i++) {
            uint16_t a = (uint16_t)((s_ptr & ~0x0F) | ((s_ptr + i) & 0x0F));
            fake_24c04[a & 511] = s_tx[1 + i];
        }
        s_busy_until_us = fake_time_us + 5000;       // 5 ms write cycle
        fake_write_ops++;
    }
    return 0;
}
uint8_t FakeWire::requestFrom(uint8_t addr, uint8_t n) {
    if (!chip_answers(addr)) return 0;
    s_rx_len = n; s_rx_pos = 0;
    for (int i = 0; i < n; i++) s_rx[i] = fake_24c04[(s_ptr + i) & 511];
    s_ptr = (uint16_t)(s_ptr + n);
    return n;
}
int FakeWire::available() { return s_rx_len - s_rx_pos; }
int FakeWire::read() { return (s_rx_pos < s_rx_len) ? s_rx[s_rx_pos++] : -1; }

// ---- Stubs for the parts of the firmware not under test --------------------
bool safety_exit_requested(void) { return false; }
void safety_exit_init(void) {}
bool safety_was_wdt_reset(void) { return false; }
void safety_wdt_arm_for_hang(void) {}

// ============================================================================
// Test helpers
// ============================================================================
static int s_checks = 0, s_fails = 0;
static uint32_t s_now = 0;

static void check(bool cond, const char* what) {
    s_checks++;
    printf("  [%s] %s\n", cond ? "PASS" : "FAIL", what);
    if (!cond) s_fails++;
}

static void set_time(uint32_t ms) {
    uint64_t t = (uint64_t)ms * 1000ULL;
    if (t > fake_time_us) fake_time_us = t;
}

// Runs the driver tasks like the superloop: keypad 5 ms, UART/actuators 10 ms
static void run_ms(uint32_t ms) {
    uint32_t end = s_now + ms;
    while (s_now < end) {
        s_now += 5;
        set_time(s_now);
        keypad_scan_task(s_now);
        if (s_now % 10 == 0) {
            uart_poll_task(s_now);
            actuator_update_task(s_now);
        }
    }
}

static std::vector<std::string> lines_of(const std::string& s) {
    std::vector<std::string> v;
    size_t start = 0;
    while (start < s.size()) {
        size_t e = s.find("\r\n", start);
        if (e == std::string::npos) e = s.size();
        v.push_back(s.substr(start, e - start));
        start = e + 2;
    }
    return v;
}

static std::vector<std::string> run_dump(void) {
    Serial.out.clear();
    Serial.in += "DUMP\n";
    run_ms(400);
    return lines_of(Serial.out);
}

static bool contains(const std::string& hay, const char* needle) {
    return hay.find(needle) != std::string::npos;
}

static uint16_t slot_seq(int slot) {
    int a = 0x30 + slot * 8;
    return (uint16_t)((fake_24c04[a] << 8) | fake_24c04[a + 1]);
}

static void fresh_chip(void) {
    memset(fake_24c04, 0xFF, sizeof(fake_24c04));
    memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
    fake_bus_cut = false;
    fake_page_cross_writes = 0;
    drivers_init();
}

// ============================================================================
int main(void) {
    printf("=== Student 3 driver tests (drivers_hw.cpp on a simulated 24C04) ===\n");

    // --- 1. Fresh chip is formatted --------------------------------------
    printf("-- Boot / format\n");
    fresh_chip();
    check(fake_24c04[0] == 0xA5 && fake_24c04[1] == 0x5A && fake_24c04[2] == 0x02,
          "Fresh 24C04 gets magic A5 5A + layout version 02");
    AuthStorage auth;
    uint8_t factory[PIN_HASH_LEN];
    security_hash_pin("1234", 4, SYSTEM_HASH_SALT, factory);
    check(eeprom_load_auth(&auth) && memcmp(auth.pin_hash, factory, PIN_HASH_LEN) == 0 &&
          auth.fail_count == 0 && auth.lockout_active == 0,
          "Auth block holds the factory PIN hash (1234), no lockout");
    check(fake_page_cross_writes == 0,
          "No write crossed a 16-byte page (auth block at 0x004-0x017 was split)");
    check(contains(Serial.out, "\"type\":\"BOOT\""), "BOOT JSON line sent on the UART");

    // --- 2. Ring buffer: 25 events -> DUMP shows newest 20, oldest first --
    printf("-- Audit ring buffer\n");
    for (int i = 1; i <= 25; i++) {
        eeprom_append_audit(EVT_ACCESS_GRANTED, (uint8_t)i, (uint32_t)(i * 10));
    }
    std::vector<std::string> d = run_dump();
    std::vector<std::string> recs;
    for (const auto& l : d) if (!l.empty() && l[0] == '#') recs.push_back(l);
    check(recs.size() == 20, "DUMP after 25 events prints exactly 20 records");
    check(!recs.empty() && contains(recs.front(), "seq=6 ") && contains(recs.back(), "seq=25 "),
          "Oldest first: seq 6 ... seq 25");
    bool in_order = true;
    for (size_t i = 0; i < recs.size(); i++) {
        std::string want = "seq=" + std::to_string(6 + i) + " ";
        if (!contains(recs[i], want.c_str())) in_order = false;
    }
    check(in_order, "No gaps: sequence numbers are consecutive");
    check(contains(Serial.out, "evt=GRANT det=25") && contains(Serial.out, "t=250s"),
          "Records keep event, detail and timestamp");
    check(fake_page_cross_writes == 0, "Ring writes never cross a page");

    // --- 3. Reset: head is rebuilt from sequence numbers ------------------
    printf("-- Head rebuilt after reset (no head pointer stored)\n");
    drivers_init();                                     // MCU reset, chip keeps data
    eeprom_append_audit(EVT_SYSTEM_BOOT, 0, 0);
    check(slot_seq(5) == 26, "After reset the next record (seq 26) goes to slot 5, after seq 25");

    // --- 4. Corrupt record is skipped and marked ---------------------------
    printf("-- CRC per record\n");
    fake_24c04[0x30 + 10 * 8 + 4] ^= 0xFF;              // Damage slot 10 (seq 11)
    d = run_dump();
    int crc_err = 0;
    for (const auto& l : d) if (contains(l, "[CRC ERR]")) crc_err++;
    check(crc_err == 1, "Damaged record shows as [CRC ERR], the rest still print");
    drivers_init();
    eeprom_append_audit(EVT_SYSTEM_BOOT, 0, 0);
    check(slot_seq(6) == 27, "Rebuild still finds the newest valid record (next = seq 27)");

    // --- 5. Power loss in the middle of a record write --------------------
    printf("-- Torn write (RESET during a log write)\n");
    fake_24c04[0x30 + 7 * 8 + 0] = 0x00;                // Only seq 28 written...
    fake_24c04[0x30 + 7 * 8 + 1] = 28;                  // ...rest of the old record left
    drivers_init();
    eeprom_append_audit(EVT_SYSTEM_BOOT, 0, 0);
    check(slot_seq(7) == 28, "Torn record fails CRC; the log continues at seq 28 in the same slot");

    // --- 6. Duplicated auth block -----------------------------------------
    printf("-- Auth block A/B copies\n");
    fake_24c04[0x004 + 3] ^= 0xFF;                      // Corrupt copy A
    drivers_init();
    check(eeprom_load_auth(&auth) && memcmp(auth.pin_hash, factory, PIN_HASH_LEN) == 0,
          "Copy A corrupt -> auth loaded from copy B");
    check(memcmp(&fake_24c04[0x004], &fake_24c04[0x018], 20) == 0,
          "Copy A repaired from copy B");
    auth.fail_count = 2;
    auth.lockout_tier = 3;
    auth.lockout_active = 1;
    check(eeprom_save_auth(&auth), "Save auth");
    drivers_init();
    AuthStorage back;
    check(eeprom_load_auth(&back) && back.fail_count == 2 && back.lockout_tier == 3 &&
          back.lockout_active == 1, "Lockout state survives a reset (I4)");
    fake_24c04[0x004 + 3] ^= 0xFF;
    fake_24c04[0x018 + 3] ^= 0xFF;                      // Both copies bad
    check(!eeprom_load_auth(&back), "Both copies corrupt -> load fails (FSM goes to SAFE_FAULT)");
    check(!eeprom_probe_recovery(), "...and recovery is refused, so the door stays locked");

    // --- 7. SDA cut: fault, internal fallback log, recovery ---------------
    printf("-- I2C fault and internal EEPROM fallback (T7)\n");
    fresh_chip();
    eeprom_append_audit(EVT_SYSTEM_BOOT, 0, 1);
    fake_bus_cut = true;
    run_ms(600);
    check(!eeprom_is_healthy(), "Idle ACK probe detects the cut SDA within 0.5 s");
    check(!eeprom_load_auth(&auth), "Auth cannot be read while the bus is cut");
    check(!eeprom_append_audit(EVT_PIN_WRONG, 1, 5), "Append reports the 24C04 failure...");
    d = run_dump();
    std::string all;
    for (const auto& l : d) all += l + "\n";
    check(contains(all, "INTERNAL FALLBACK") && contains(all, "evt=EEPROM_FAULT") &&
          contains(all, "evt=DENY"), "...and DUMP shows EEPROM_FAULT + the event from internal EEPROM");
    fake_bus_cut = false;
    check(eeprom_probe_recovery() && eeprom_is_healthy(), "Bus restored -> recovery succeeds");
    eeprom_append_audit(EVT_HW_RECOVERED, 1, 9);
    d = run_dump();
    all.clear();
    for (const auto& l : d) all += l + "\n";
    check(contains(all, "(24C04)") && contains(all, "evt=BOOT") && contains(all, "evt=EEPROM_RECOVERED"),
          "After recovery the 24C04 log continues where it stopped");

    // --- 8. UART parser robustness and agent commands ---------------------
    printf("-- UART parser (T12) and agent commands\n");
    Serial.out.clear();
    std::string junk;
    for (int i = 0; i < 200; i++) junk += (char)(1 + (i * 37) % 254);
    Serial.in += junk + "\nSTATUS\n";
    run_ms(300);
    check(contains(Serial.out, "\"type\":\"STATUS\""), "200 junk bytes are dropped; STATUS still answers");
    Serial.out.clear();
    Serial.in += std::string(100, 'A') + "DUMP\n";
    run_ms(100);
    check(!contains(Serial.out, "AUDIT LOG DUMP"), "An overlong line is discarded, not executed");

    AgentDecision dec;
    check(!uart_agent_online(s_now), "Agent offline before it says anything");
    Serial.in += "{\"cmd\":\"ACK\"}\n";
    run_ms(20);
    check(uart_agent_online(s_now) && !uart_pop_agent_decision(&dec),
          "ACK marks the agent online and is not a decision");
    Serial.in += "{\"cmd\":\"ALLOW\"}\n";
    run_ms(20);
    check(uart_pop_agent_decision(&dec) && dec.type == AGENT_CMD_ALLOW, "ALLOW parsed");
    Serial.in += "{\"cmd\":\"OTP\",\"code\":\"4829\"}\n";
    run_ms(20);
    check(uart_pop_agent_decision(&dec) && dec.type == AGENT_CMD_OTP &&
          strcmp(dec.otp_code, "4829") == 0, "OTP code 4829 parsed");
    Serial.in += "{\"cmd\":\"OTP\",\"code\":\"48x9\"}\n";
    run_ms(20);
    check(!uart_pop_agent_decision(&dec), "Malformed OTP code rejected");
    Serial.in += "{\"cmd\":\"LOCKOUT\",\"sec\":60}\n";
    run_ms(20);
    check(uart_pop_agent_decision(&dec) && dec.type == AGENT_CMD_LOCKOUT && dec.lockout_sec == 60,
          "LOCKOUT 60 s parsed");
    Serial.in += "{\"cmd\":\"LOCKOUT\",\"sec\":99999}\n";
    run_ms(20);
    check(uart_pop_agent_decision(&dec) && dec.lockout_sec == BASE_LOCKOUT_SEC,
          "Out-of-range LOCKOUT seconds fall back to 30 s");
    run_ms(3100);
    check(!uart_agent_online(s_now), "No message for 3 s -> agent offline");

    // --- 9. Keypad: debounce, timestamps, stuck key ------------------------
    printf("-- Keypad (T8)\n");
    while (keypad_pop_key() != '\0') {}
    fake_key_row = 1; fake_key_col = 1;                 // '5'
    uint32_t press_start = s_now;
    run_ms(60);
    fake_key_row = -1;
    run_ms(60);
    uint32_t t_key = 0;
    char k = keypad_pop_key_timed(&t_key);
    check(k == '5' && keypad_pop_key() == '\0', "One press of '5' gives exactly one key");
    check(t_key >= press_start + 20 && t_key <= press_start + 30,
          "Key timestamp = press time + 20 ms debounce (5 ms resolution)");

    for (int i = 0; i < 10; i++) {                      // Contact bounce
        fake_key_row = (i % 2) ? -1 : 2; fake_key_col = 0;
        run_ms(5);
    }
    fake_key_row = -1;
    run_ms(50);
    check(keypad_pop_key() == '\0', "A key bouncing every 5 ms is never accepted");

    Serial.out.clear();
    fake_key_row = 3; fake_key_col = 2;                 // '#'
    run_ms(6000);
    check(keypad_pop_key() == '#' && keypad_pop_key() == '\0',
          "Key held 6 s gives one key, no repeats");
    check(contains(Serial.out, "KEY_STUCK"), "Stuck key flagged after 5 s");
    fake_key_row = -1;
    run_ms(50);
    check(contains(Serial.out, "KEY_RELEASED"), "Release reported");

    // --- 10. Relay hard auto-off -----------------------------------------
    printf("-- Relay hard limit (I2)\n");
    Serial.out.clear();
    door_relay_set(true);
    run_ms(5050);
    check(door_relay_is_open(), "Relay still on at 5.05 s (FSM relocks at 5 s)");
    run_ms(100);
    check(!door_relay_is_open() && contains(Serial.out, "RELAY_HARD_CUTOFF"),
          "Relay forced off at 5.1 s even if the FSM never turns it off");
    door_relay_set(true);
    for (int i = 0; i < 500; i++) { door_relay_set(true); run_ms(20); }  // EMERGENCY re-arms
    check(door_relay_is_open(), "Re-armed every tick (EMERGENCY) it stays on for 10 s");
    door_relay_set(false);

    // --- 11. LCD rewrites only changed lines ------------------------------
    printf("-- LCD\n");
    lcd_set_lines("LOCKED / READY", "PIN: ____");
    lcd_refresh_task();
    int before = fake_lcd_prints;
    lcd_set_lines("LOCKED / READY", "PIN: *___");
    lcd_refresh_task();
    check(fake_lcd_prints - before == 1, "Only the changed line is rewritten");
    before = fake_lcd_prints;
    lcd_set_lines("LOCKED / READY", "PIN: *___");
    lcd_refresh_task();
    check(fake_lcd_prints == before, "Unchanged text causes no LCD write");
    check(strncmp(fake_lcd[1], "PIN: *___       ", 16) == 0, "Screen shows the padded text");

    printf("=== %d checks, %d failed ===\n", s_checks, s_fails);
    return s_fails == 0 ? 0 : 1;
}
