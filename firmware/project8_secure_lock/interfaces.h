#ifndef INTERFACES_H
#define INTERFACES_H

#include <stdint.h>
#include <stdbool.h>
#include "config.h"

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
    EVT_AGENT_ONLINE       = 0x0E  // Agent link (re)established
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
void uart_send_event_notice(const char* event_name, int32_t value);
// Sent every 1 s: {"type":"HB","st":"IDLE","tier":0}
void uart_send_heartbeat(const char* state_name, uint8_t lockout_tier);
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

#endif // INTERFACES_H
