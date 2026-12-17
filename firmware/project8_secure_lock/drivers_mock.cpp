#include "config.h"

#if USE_MOCK_DRIVERS == 1

#include <Arduino.h>
#include <EEPROM.h>
#include <LiquidCrystal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "interfaces.h"
#include "security_hash.h"

// ============================================================================
// Reference / Standalone Drivers for Student 2 Testing in Proteus & Serial
// - Supports real Proteus 4x4 KEYPAD-PHONE + LM016L 4-bit LCD + AVR EEPROM
// - Also supports Serial test key injection ("!1!2!3!4!#") & fault toggle ("!F")
// - Student 3 can replace internal EEPROM with external 24C04 I2C driver by
//   setting USE_MOCK_DRIVERS to 0 and providing drivers_hw.cpp.
// ============================================================================

// ---- EEPROM Memory Map (Total: 32 + 20*8 = 192 bytes) ----------------------
#define EEP_MAGIC_ADDR        0x0000
#define EEP_MAGIC_VALUE       0xA9U   // Bumped: layout changed for SHA-256 hash
#define EEP_AUTH_ADDR         0x0002  // sizeof(AuthStorage) = 19 bytes (..0x14)
#define EEP_RING_HEAD_ADDR    0x0018  // uint8_t (0..19)
#define EEP_RING_COUNT_ADDR   0x0019  // uint8_t (0..20)
#define EEP_RING_BASE_ADDR    0x0020  // 20 * 8-byte AuditRecord

// ---- LCD Instance (LM016L 4-bit parallel) ----------------------------------
static LiquidCrystal g_lcd(
    PIN_LCD_RS, PIN_LCD_EN,
    PIN_LCD_D4, PIN_LCD_D5, PIN_LCD_D6, PIN_LCD_D7
);
static char g_lcd_l1[17] = "";
static char g_lcd_l2[17] = "";
static bool g_lcd_dirty  = true;

// ---- Keypad Debounce State Machine -----------------------------------------
static const uint8_t KP_ROWS[KEYPAD_ROWS] = {PIN_KP_ROW0, PIN_KP_ROW1, PIN_KP_ROW2, PIN_KP_ROW3};
static const uint8_t KP_COLS[KEYPAD_COLS] = {PIN_KP_COL0, PIN_KP_COL1, PIN_KP_COL2};
// Standard Proteus KEYPAD-PHONE 4x3 layout
static const char KP_MAP[KEYPAD_ROWS][KEYPAD_COLS] = {
    {'1', '2', '3'},
    {'4', '5', '6'},
    {'7', '8', '9'},
    {'*', '0', '#'}
};

static char     g_kp_stable_key   = '\0';
static char     g_kp_raw_last     = '\0';
static uint8_t  g_kp_debounce_cnt = 0U;   // 4 * 5ms = 20ms debounce
static char     g_key_fifo[8];
static uint32_t g_key_time[8];
static uint8_t  g_key_head        = 0U;
static uint8_t  g_key_tail        = 0U;

// ---- Actuators & Fault Injection State -------------------------------------
static bool     g_relay_open      = false;
static bool     g_buzzer_active   = false;
static uint32_t g_buzzer_start_ms = 0UL;
static uint16_t g_buzzer_dur_ms   = 0U;
static bool     g_eeprom_healthy  = true;

// ---- UART Parser & Non-Blocking Audit Dump Streamer ------------------------
static char          g_rx_line[96];
static uint8_t       g_rx_len          = 0U;
static bool          g_bang_prefix     = false;
static AgentDecision g_pending_cmd     = {AGENT_CMD_NONE, "", 0U};
static bool          g_dump_active     = false;
static uint8_t       g_dump_remaining  = 0U;
static uint8_t       g_dump_cursor     = 0U;
static uint8_t       g_dump_printed    = 0U;
static bool          g_agent_seen      = false;
static uint32_t      g_agent_last_rx_ms = 0UL;

static void push_key_fifo(char k) {
    uint8_t next = (uint8_t)((g_key_head + 1U) % sizeof(g_key_fifo));
    if (next != g_key_tail) {
        g_key_fifo[g_key_head] = k;
        g_key_time[g_key_head] = millis();
        g_key_head = next;
    }
}

static uint8_t compute_record_checksum(const AuditRecord* rec) {
    const uint8_t* bytes = (const uint8_t*)rec;
    uint8_t x = 0x5AU;
    for (uint8_t i = 0U; i < 7U; i++) {
        x ^= bytes[i];
    }
    return x;
}

static void format_eeprom_if_needed(void) {
    if (EEPROM.read(EEP_MAGIC_ADDR) != EEP_MAGIC_VALUE) {
        AuthStorage init_auth;
        security_hash_pin(
            DEFAULT_FACTORY_PIN, (uint8_t)strlen(DEFAULT_FACTORY_PIN), SYSTEM_HASH_SALT,
            init_auth.pin_hash
        );
        init_auth.fail_count     = 0U;
        init_auth.lockout_tier   = 0U;
        init_auth.lockout_active = 0U;

        EEPROM.put(EEP_AUTH_ADDR, init_auth);
        EEPROM.update(EEP_RING_HEAD_ADDR, 0U);
        EEPROM.update(EEP_RING_COUNT_ADDR, 0U);
        EEPROM.update(EEP_MAGIC_ADDR, EEP_MAGIC_VALUE);
    }
}

void drivers_init(void) {
    Serial.begin(9600);

    pinMode(PIN_DOOR_RELAY, OUTPUT);
    digitalWrite(PIN_DOOR_RELAY, LOW);

    pinMode(PIN_BUZZER, OUTPUT);
    digitalWrite(PIN_BUZZER, LOW);

    for (uint8_t r = 0U; r < KEYPAD_ROWS; r++) {
        pinMode(KP_ROWS[r], INPUT);
    }
    for (uint8_t c = 0U; c < KEYPAD_COLS; c++) {
        pinMode(KP_COLS[c], INPUT_PULLUP);
    }

    g_lcd.begin(16, 2);
    g_lcd.clear();

    format_eeprom_if_needed();
    Serial.println(F("{\"type\":\"BOOT\",\"fw\":\"P8_TEFSM_v1\",\"mode\":\"FAIL_CLOSED\"}"));
}

// ---- Keypad Scanning (Zero delayMicroseconds; pure digital multiplexing) ---
static char scan_matrix_once(void) {
    char detected = '\0';
    for (uint8_t r = 0U; r < KEYPAD_ROWS; r++) {
        pinMode(KP_ROWS[r], OUTPUT);
        digitalWrite(KP_ROWS[r], LOW);

        for (uint8_t c = 0U; c < KEYPAD_COLS; c++) {
            if (digitalRead(KP_COLS[c]) == LOW) {
                detected = KP_MAP[r][c];
                break;
            }
        }

        pinMode(KP_ROWS[r], INPUT); // Hi-Z prevents row shorting on multi-press
        if (detected != '\0') {
            break;
        }
    }
    return detected;
}

void keypad_scan_task(uint32_t now_ms) {
    (void)now_ms;
    char raw = scan_matrix_once();

    if (raw == g_kp_raw_last) {
        if (g_kp_debounce_cnt < 4U) {
            g_kp_debounce_cnt++;
        }
        if (g_kp_debounce_cnt == 4U && raw != g_kp_stable_key) {
            g_kp_stable_key = raw;
            if (raw != '\0') {
                push_key_fifo(raw);
            }
        }
    } else {
        g_kp_raw_last = raw;
        g_kp_debounce_cnt = 0U;
    }
}

char keypad_pop_key(void) {
    return keypad_pop_key_timed(NULL);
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

// ---- Actuators -------------------------------------------------------------
void door_relay_set(bool unlocked) {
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
}

// ---- Buffered 16x2 LCD -----------------------------------------------------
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
    char p1[17];
    char p2[17];
    copy_padded_16(p1, line1);
    copy_padded_16(p2, line2);

    if (strncmp(g_lcd_l1, p1, 16) != 0 || strncmp(g_lcd_l2, p2, 16) != 0) {
        memcpy(g_lcd_l1, p1, 17);
        memcpy(g_lcd_l2, p2, 17);
        g_lcd_dirty = true;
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
    if (!g_lcd_dirty) {
        return;
    }
    g_lcd_dirty = false;
    g_lcd.setCursor(0, 0);
    g_lcd.print(g_lcd_l1);
    g_lcd.setCursor(0, 1);
    g_lcd.print(g_lcd_l2);
}

// ---- EEPROM & Circular Ring Buffer -----------------------------------------
bool eeprom_is_healthy(void) {
    return g_eeprom_healthy;
}

bool eeprom_probe_recovery(void) {
    return g_eeprom_healthy;
}

bool eeprom_load_auth(AuthStorage* out_auth) {
    if (!g_eeprom_healthy) {
        return false;
    }
    EEPROM.get(EEP_AUTH_ADDR, *out_auth);
    return true;
}

bool eeprom_save_auth(const AuthStorage* auth) {
    if (!g_eeprom_healthy) {
        return false;
    }
    EEPROM.put(EEP_AUTH_ADDR, *auth);
    return true;
}

bool eeprom_append_audit(AuditEventType evt, uint8_t detail, uint32_t uptime_s) {
    if (!g_eeprom_healthy) {
        return false;
    }
    uint8_t head  = EEPROM.read(EEP_RING_HEAD_ADDR);
    uint8_t count = EEPROM.read(EEP_RING_COUNT_ADDR);
    if (head >= AUDIT_LOG_CAPACITY) {
        head = 0U;
    }

    AuditRecord rec;
    rec.timestamp_s = uptime_s;
    rec.event_type  = (uint8_t)evt;
    rec.detail      = detail;
    rec.reserved    = 0U;
    rec.checksum    = compute_record_checksum(&rec);

    uint16_t addr = (uint16_t)(EEP_RING_BASE_ADDR + (uint16_t)head * sizeof(AuditRecord));
    EEPROM.put(addr, rec);

    head = (uint8_t)((head + 1U) % AUDIT_LOG_CAPACITY);
    if (count < AUDIT_LOG_CAPACITY) {
        count++;
    }
    EEPROM.update(EEP_RING_HEAD_ADDR, head);
    EEPROM.update(EEP_RING_COUNT_ADDR, count);
    return true;
}

// ---- UART JSON / Command Parser & Non-Blocking Audit Dump ------------------
NO_SWITCH_TABLE static fstr_t audit_event_label(uint8_t code) {
    switch (code) {
        case EVT_SYSTEM_BOOT:        return FS("BOOT");
        case EVT_ACCESS_GRANTED:     return FS("GRANT");
        case EVT_PIN_WRONG:          return FS("PIN_ERR");
        case EVT_LOCKOUT_START:      return FS("LOCK_ON");
        case EVT_LOCKOUT_END:        return FS("LOCK_OFF");
        case EVT_OTP_CHALLENGE:      return FS("OTP_REQ");
        case EVT_OTP_GRANTED:        return FS("OTP_OK");
        case EVT_OTP_FAILED:         return FS("OTP_FAIL");
        case EVT_AGENT_OFFLINE:      return FS("AI_OFFLINE");
        case EVT_AGENT_FORCE_LOCK:   return FS("AI_LOCK");
        case EVT_HW_FAULT_I2C:       return FS("HW_FAULT");
        case EVT_HW_RECOVERED:       return FS("HW_RECOV");
        case EVT_EMERGENCY_EXIT:     return FS("EMERG_EXIT");
        case EVT_AGENT_ONLINE:       return FS("AI_ONLINE");
        case EVT_WDT_RESET:          return FS("WDT_RESET");
        default:                     return FS("UNKNOWN");
    }
}

static void start_nonblocking_dump(void) {
    if (!g_eeprom_healthy) {
        Serial.println(F("{\"type\":\"DUMP_ERR\",\"msg\":\"EEPROM_FAULT\"}"));
        return;
    }
    uint8_t head  = EEPROM.read(EEP_RING_HEAD_ADDR);
    uint8_t count = EEPROM.read(EEP_RING_COUNT_ADDR);
    if (count > AUDIT_LOG_CAPACITY) {
        count = AUDIT_LOG_CAPACITY;
    }

    Serial.print(F("--- AUDIT LOG DUMP ("));
    Serial.print(count);
    Serial.println(F(" records) ---"));

    if (count == 0U) {
        Serial.println(F("--- END DUMP ---"));
        return;
    }

    g_dump_cursor    = (count < AUDIT_LOG_CAPACITY)
                       ? 0U
                       : head; // Oldest entry in circular ring buffer
    g_dump_remaining = count;
    g_dump_printed   = 0U;
    g_dump_active    = true;
}

static void step_nonblocking_dump(void) {
    if (!g_dump_active) {
        return;
    }
    if (g_dump_remaining == 0U) {
        Serial.println(F("--- END DUMP ---"));
        g_dump_active = false;
        return;
    }

    uint16_t addr = (uint16_t)(EEP_RING_BASE_ADDR + (uint16_t)g_dump_cursor * sizeof(AuditRecord));
    AuditRecord rec;
    EEPROM.get(addr, rec);
    bool valid = (compute_record_checksum(&rec) == rec.checksum);

    g_dump_printed++;
    Serial.print('#');
    Serial.print(g_dump_printed);
    Serial.print(F(" t="));
    Serial.print(rec.timestamp_s);
    Serial.print(F("s evt="));
    Serial.print(audit_event_label(rec.event_type));
    Serial.print(F(" det="));
    Serial.print(rec.detail);
    Serial.println(valid ? F(" [OK]") : F(" [CORRUPT]"));

    g_dump_cursor = (uint8_t)((g_dump_cursor + 1U) % AUDIT_LOG_CAPACITY);
    g_dump_remaining--;
}

static void handle_rx_command(const char* line, uint32_t now_ms) {
    if (STRCMP_FS(line, "DUMP") == 0 || STRSTR_FS(line, "\"DUMP\"") != NULL) {
        start_nonblocking_dump();
        return;
    }

    // Any JSON command line proves the agent is alive
    if (line[0] == '{' && STRSTR_FS(line, "\"cmd\"") != NULL) {
        g_agent_seen = true;
        g_agent_last_rx_ms = now_ms;
    }

    // Heartbeat reply only: marks the agent online, never a decision
    if (STRSTR_FS(line, "\"ACK\"") != NULL) {
        return;
    }

    if (STRSTR_FS(line, "\"ALLOW\"") != NULL) {
        g_pending_cmd.type = AGENT_CMD_ALLOW;
        return;
    }

    if (STRSTR_FS(line, "\"OTP\"") != NULL || STRSTR_FS(line, "\"OTP_CHALLENGE\"") != NULL) {
        // Extracts 4-digit code after "code":"XXXX" or "otp":"XXXX"
        const char* p = STRSTR_FS(line, "\"code\"");
        if (p == NULL) {
            p = STRSTR_FS(line, "\"otp\"");
        }
        if (p != NULL) {
            const char* colon = strchr(p, ':');
            if (colon != NULL) {
                while (*colon != '\0' && (*colon < '0' || *colon > '9')) {
                    colon++;
                }
                if (strlen(colon) >= OTP_LEN) {
                    memcpy(g_pending_cmd.otp_code, colon, OTP_LEN);
                    g_pending_cmd.otp_code[OTP_LEN] = '\0';
                    g_pending_cmd.type = AGENT_CMD_OTP;
                }
            }
        }
        return;
    }

    if (STRSTR_FS(line, "\"LOCKOUT\"") != NULL || STRSTR_FS(line, "\"SET_LOCKOUT\"") != NULL) {
        uint16_t sec = (uint16_t)BASE_LOCKOUT_SEC;
        const char* p = STRSTR_FS(line, "\"sec\"");
        if (p != NULL) {
            const char* colon = strchr(p, ':');
            if (colon != NULL) {
                int parsed = atoi(colon + 1);
                if (parsed > 0 && parsed <= 3600) {
                    sec = (uint16_t)parsed;
                }
            }
        }
        g_pending_cmd.lockout_sec = sec;
        g_pending_cmd.type = AGENT_CMD_LOCKOUT;
    }
}

void uart_poll_task(uint32_t now_ms) {
    // Process up to 16 incoming UART bytes per 10ms slice (non-blocking)
    uint8_t budget = 16U;
    while (Serial.available() > 0 && budget > 0U) {
        budget--;
        char c = (char)Serial.read();

        // Test shortcut "!X": inject keypad key X or toggle simulated EEPROM fault "!F"
        if (g_bang_prefix) {
            g_bang_prefix = false;
            if (c == 'F' || c == 'f') {
                g_eeprom_healthy = !g_eeprom_healthy;
            } else if ((c >= '0' && c <= '9') || c == '*' || c == '#') {
                push_key_fifo(c);
            }
            continue;
        }
        if (c == '!' && g_rx_len == 0U) {
            g_bang_prefix = true;
            continue;
        }

        if (c == '\r' || c == '\n') {
            if (g_rx_len > 0U) {
                g_rx_line[g_rx_len] = '\0';
                handle_rx_command(g_rx_line, now_ms);
                g_rx_len = 0U;
            }
        } else if (g_rx_len < (sizeof(g_rx_line) - 1U)) {
            g_rx_line[g_rx_len++] = c;
        }
    }

    // Stream 1 audit record per 10ms tick if DUMP is in progress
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

#endif // USE_MOCK_DRIVERS == 1
