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
    EVT_AGENT_TIMEOUT_DENY = 0x09, // Fail-Closed supervisory denial
    EVT_AGENT_FORCE_LOCK   = 0x0A,
    EVT_HW_FAULT_I2C       = 0x0B,
    EVT_HW_RECOVERED       = 0x0C
} AuditEventType;

// 8-byte compact EEPROM Audit Record
typedef struct {
    uint32_t timestamp_s;   // Uptime seconds at event occurrence
    uint8_t  event_type;    // AuditEventType
    uint8_t  detail;        // e.g., fail_count, lockout_tier, or PIN len
    uint8_t  reserved;
    uint8_t  checksum;      // XOR integrity byte over first 7 bytes
} AuditRecord;

// Persistent Authentication Metadata in EEPROM
typedef struct {
    uint32_t pin_hash;      // Salted 32-bit FNV-1a PIN digest
    uint8_t  fail_count;    // Consecutive wrong tries (0..2)
    uint8_t  lockout_tier;  // Exponential tier k (0 = none, 1 = 30s, 2 = 60s...)
    uint8_t  lockout_active;// 1 if locked out across reset, 0 otherwise
} AuthStorage;

// Supervisory AI Agent Commands received via COMPIM UART
typedef enum : uint8_t {
    AGENT_CMD_NONE = 0,
    AGENT_CMD_GRANT,        // {"cmd":"GRANT"}
    AGENT_CMD_OTP,          // {"cmd":"OTP","code":"4829"}
    AGENT_CMD_LOCKOUT       // {"cmd":"LOCKOUT","sec":60}
} AgentCommandType;

typedef struct {
    AgentCommandType type;
    char             otp_code[OTP_LEN + 1];
    uint16_t         lockout_sec;
} AgentDecision;

// ---- Student 3: Non-Blocking Peripheral Driver API -------------------------
void drivers_init(void);

// Keypad: scanned every 5 ms; keypad_pop_key() returns '\0' if no new press
void keypad_scan_task(uint32_t now_ms);
char keypad_pop_key(void);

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
bool uart_pop_agent_decision(AgentDecision* out_decision);
void uart_clear_pending_decision(void);

// ---- Student 4: Supervisory Watchdog API -----------------------------------
void safety_wdt_init(void);
void safety_wdt_kick(void);

#endif // INTERFACES_H
