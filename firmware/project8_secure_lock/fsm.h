#ifndef FSM_H
#define FSM_H

#include <stdint.h>
#include <stdbool.h>
#include "config.h"
#include "interfaces.h"

// ============================================================================
// Student 2: Formal Timed Extended Finite State Machine (TEFSM)
// ============================================================================

typedef enum : uint8_t {
    FSM_BOOT = 0,
    FSM_IDLE,
    FSM_PIN_ENTRY,
    FSM_VERIFY_LOCAL,
    FSM_AGENT_WAIT,     // Bonus: online AI Sentry may object (OTP / LOCKOUT)
    FSM_OTP_ENTRY,      // Bonus: Dynamic 4-digit OTP step-up challenge
    FSM_UNLOCKED,
    FSM_DENIED,
    FSM_LOCKOUT,        // Exponential back-off: min(30s * 2^(tier - 1), 900s)
    FSM_SAFE_FAULT,     // Fail-safe hardware interlock (e.g., I2C disconnect)
    FSM_EMERGENCY       // Exit button: fail-safe egress, relay held open
} FsmState;

typedef struct {
    FsmState    state;
    uint32_t    state_enter_ms;
    uint32_t    last_key_ms;
    uint32_t    last_aux_tick_ms;

    // Persistent security state mirrored from EEPROM
    AuthStorage auth;
    bool        auth_loaded;    // true once BOOT has read AuthStorage

    // AI agent link status (bonus layer is optional)
    bool        agent_online;

    // Volatile PIN entry & keystroke cadence buffers (scrubbed after use)
    char        pin_buf[MAX_PIN_LEN + 1];
    uint8_t     pin_len;
    uint8_t     last_valid_pin_len;
    uint16_t    dt_ms[MAX_PIN_LEN - 1]; // Inter-keystroke flight times (ms)

    // Volatile OTP challenge buffers (scrubbed after use)
    char        expected_otp[OTP_LEN + 1];
    char        otp_buf[OTP_LEN + 1];
    uint8_t     otp_len;

    // Active lockout target duration (ms)
    uint32_t    lockout_duration_ms;
    uint32_t    last_lcd_sec;

    // Temporary UI denial lines
    char        deny_line1[17];
    char        deny_line2[17];
} FsmContext;

// Initializes FSM context and enters FSM_BOOT
void fsm_init(uint32_t now_ms);

// Non-blocking periodic state machine step (called every 20 ms)
void fsm_update_task(uint32_t now_ms);

// Read-only state accessors for telemetry / debugging
FsmState fsm_get_state(void);
const char* fsm_get_state_name(FsmState st);
uint8_t fsm_get_lockout_tier(void);
uint32_t fsm_compute_lockout_sec(uint8_t tier);

#endif // FSM_H
