#ifndef INTERFACES_H
#define INTERFACES_H

#include <stdint.h>
#include <stdbool.h>
#include "config.h"

// ---- Flash-resident strings (SRAM saving) ----------------------------------
// The ATmega328P has only 2 KB of SRAM, and every plain "literal" is copied
// into SRAM at boot. FS("...") keeps a literal in flash instead. fstr_t is the
// type of such a string. On the PC testers both fall back to plain const char*.
#ifdef __AVR__
#include <avr/pgmspace.h>
class __FlashStringHelper;
typedef const __FlashStringHelper* fstr_t;
#define FS(s)            (reinterpret_cast<fstr_t>(PSTR(s)))
#define FS_PTR(fs)       (reinterpret_cast<const char*>(fs))
#define FS_CHAR(fs, i)   ((char)pgm_read_byte(FS_PTR(fs) + (i)))
#define FS_COPY(d, fs, n) strncpy_P((d), FS_PTR(fs), (n))
#define SNPRINTF_FS(buf, n, fmt, ...) snprintf_P((buf), (n), PSTR(fmt), __VA_ARGS__)
#define STRSTR_FS(str, lit)  strstr_P((str), PSTR(lit))
#define STRCMP_FS(str, lit)  strcmp_P((str), PSTR(lit))
// Constant lookup tables kept in flash, read back one byte at a time
#define ROM_TABLE        PROGMEM
#define ROM_BYTE(p)      pgm_read_byte(p)
// GCC turns a switch that returns strings into a pointer table in SRAM
// ("CSWTCH"). This attribute keeps such a switch as plain compare code.
#define NO_SWITCH_TABLE  __attribute__((optimize("no-tree-switch-conversion")))
#else
typedef const char* fstr_t;
#define FS(s)            (s)
#define FS_PTR(fs)       (fs)
#define FS_CHAR(fs, i)   ((fs)[(i)])
#define FS_COPY(d, fs, n) strncpy((d), (fs), (n))
#define SNPRINTF_FS(buf, n, fmt, ...) snprintf((buf), (n), fmt, __VA_ARGS__)
#define STRSTR_FS(str, lit)  strstr((str), (lit))
#define STRCMP_FS(str, lit)  strcmp((str), (lit))
#define ROM_TABLE
#define ROM_BYTE(p)      (*(p))
#define NO_SWITCH_TABLE
#endif

// ============================================================================
// Module Boundary Contracts between Student 2 (FSM), Student 3 (Drivers),
// and Student 4 (Safety, Watchdog & Host AI Agent)
// ============================================================================

// ---- Audit Event Codes Stored in 20-Entry EEPROM Ring Buffer ---------------
typedef enum : uint8_t {
    EVT_SYSTEM_BOOT        = 0x01,
    EVT_ACCESS_GRANTED     = 0x02,
    EVT_PIN_WRONG          = 0x03,
    EVT_LOCKOUT_START      = 0x04,
    EVT_LOCKOUT_END        = 0x05,
    EVT_OTP_CHALLENGE      = 0x06,
    EVT_OTP_GRANTED        = 0x07,
    EVT_OTP_FAILED         = 0x08,
    EVT_AGENT_OFFLINE      = 0x09, // Agent stopped answering; base rules only
    EVT_AGENT_FORCE_LOCK   = 0x0A,
    EVT_HW_FAULT_I2C       = 0x0B,
    EVT_HW_RECOVERED       = 0x0C,
    EVT_EMERGENCY_EXIT     = 0x0D, // Exit button pressed (fail-safe egress)
    EVT_AGENT_ONLINE       = 0x0E, // Agent link (re)established
    EVT_WDT_RESET          = 0x0F  // Booted after a 1 s watchdog reset (test T11)
} AuditEventType;

// 8-byte compact EEPROM Audit Record (used by drivers_mock.cpp and the PC FSM
// tester). The real 24C04 driver (drivers_hw.cpp) stores its own 8-byte format
// with a sequence number and CRC-8: seq(2) + ts(3) + evt(1) + detail(1) + crc(1).
typedef struct {
    uint32_t timestamp_s;   // Uptime seconds at event occurrence
    uint8_t  event_type;    // AuditEventType
    uint8_t  detail;        // e.g., fail_count, lockout_tier, or PIN len
    uint8_t  reserved;
    uint8_t  checksum;      // XOR integrity byte over first 7 bytes
} AuditRecord;

// Persistent Authentication Metadata in EEPROM
// sizeof(AuthStorage) = PIN_HASH_LEN + 3 = 19 bytes
typedef struct {
    uint8_t  pin_hash[PIN_HASH_LEN]; // Salted SHA-256 PIN digest (first 16 B)
    uint8_t  fail_count;    // Consecutive wrong tries (0..2)
    uint8_t  lockout_tier;  // Exponential tier k (0 = none, 1 = 30s, 2 = 60s...)
    uint8_t  lockout_active;// 1 if locked out across reset, 0 otherwise
} AuthStorage;

// Supervisory AI Agent decisions received via COMPIM UART, AFTER the firmware
// has already verified the PIN itself. The agent can only make access
// stricter: it can never open the door on its own.
//   {"cmd":"ACK"}  is only a heartbeat reply. It marks the agent online and
//                  is NOT a decision (the driver must not queue it).
typedef enum : uint8_t {
    AGENT_CMD_NONE = 0,
    AGENT_CMD_ALLOW,        // {"cmd":"ALLOW"}  rhythm OK, no objection
    AGENT_CMD_OTP,          // {"cmd":"OTP","code":"4829"}  step-up challenge
    AGENT_CMD_LOCKOUT       // {"cmd":"LOCKOUT","sec":60}  attack suspected
} AgentCommandType;

typedef struct {
    AgentCommandType type;
    char             otp_code[OTP_LEN + 1];
    uint16_t         lockout_sec;
} AgentDecision;

// ---- Student 3: Non-Blocking Peripheral Driver API -------------------------
void drivers_init(void);

// Keypad (4x3: '0'-'9', '*', '#'): scanned every 5 ms;
// keypad_pop_key() returns '\0' if no new press
void keypad_scan_task(uint32_t now_ms);
char keypad_pop_key(void);
// Same as keypad_pop_key(), but also returns the debounced press time (ms).
// The FSM uses it for the keystroke-cadence data (5 ms resolution).
char keypad_pop_key_timed(uint32_t* press_ms);

// Actuators: relay & non-blocking timed buzzer
void door_relay_set(bool unlocked);
bool door_relay_is_open(void);
void buzzer_beep(uint16_t duration_ms, uint32_t now_ms);
void actuator_update_task(uint32_t now_ms);

// 16x2 Character LCD: buffered so unchanged text does not flicker I2C/GPIO
void lcd_set_lines(const char* line1, const char* line2);
#ifdef __AVR__
// Flash-string variants (same behaviour, text stays in flash)
void lcd_set_lines(fstr_t line1, fstr_t line2);
void lcd_set_lines(fstr_t line1, const char* line2);
#endif
void lcd_refresh_task(void);

// EEPROM (24C04 I2C with bus-hang timeout): returns false on I2C disconnect
bool eeprom_load_auth(AuthStorage* out_auth);
bool eeprom_save_auth(const AuthStorage* auth);
bool eeprom_append_audit(AuditEventType evt, uint8_t detail, uint32_t uptime_s);
bool eeprom_is_healthy(void);
bool eeprom_probe_recovery(void);

// UART / COMPIM Telemetry & Non-Blocking Audit Dump
void uart_poll_task(uint32_t now_ms);
void uart_send_auth_telemetry(const uint16_t* dt_ms,
                              uint8_t dt_count,
                              uint8_t pin_len,
                              uint8_t fail_count,
                              uint8_t lockout_tier);
// Event / state names are flash strings: pass them with FS("NAME").
void uart_send_event_notice(fstr_t event_name, int32_t value);
// Sent every 1 s: {"type":"HB","st":"IDLE","tier":0}
void uart_send_heartbeat(fstr_t state_name, uint8_t lockout_tier);
bool uart_pop_agent_decision(AgentDecision* out_decision);
void uart_clear_pending_decision(void);
// true while any line from the agent arrived within AGENT_OFFLINE_TIMEOUT_MS
bool uart_agent_online(uint32_t now_ms);

// ---- Student 4: Supervisory Watchdog & Emergency Exit API -----------------
void safety_wdt_init(void);
void safety_wdt_kick(void);
void safety_exit_init(void);
// Returns true once per exit-button press (INT0 falling edge), then clears.
bool safety_exit_requested(void);
// true if this boot was caused by a watchdog reset (MCUSR.WDRF, read at boot)
bool safety_was_wdt_reset(void);
// Arms the 1 s watchdog for the HANG test (only does work if PROTEUS_WDT_DEMO)
void safety_wdt_arm_for_hang(void);

#endif // INTERFACES_H
