#include "fsm.h"
#include "security_hash.h"
#include <stdio.h>
#include <string.h>

static FsmContext g_fsm;

// ---- Internal Helper Prototypes --------------------------------------------
static void transition_to(FsmState next_state, uint32_t now_ms);
static void enter_denied(const char* l1, const char* l2, uint16_t beep_ms, uint32_t now_ms);
static void start_tier_lockout(uint8_t tier, uint32_t override_sec, uint32_t now_ms);
static void scrub_sensitive_buffers(void);
static void render_masked_input(const char* prefix, uint8_t count, uint8_t max_slots);
static uint32_t uptime_seconds(uint32_t now_ms);

// ---- Mathematical Exponential Back-off Law: T_lock(k) = 30 * 2^(k-1) -------
uint32_t fsm_compute_lockout_sec(uint8_t tier) {
    if (tier == 0U) {
        return BASE_LOCKOUT_SEC;
    }
    uint8_t clamped = (tier > MAX_LOCKOUT_TIER) ? MAX_LOCKOUT_TIER : tier;
    return BASE_LOCKOUT_SEC * (1UL << (clamped - 1U));
}

const char* fsm_get_state_name(FsmState st) {
    switch (st) {
        case FSM_BOOT:         return "BOOT";
        case FSM_IDLE:         return "IDLE";
        case FSM_PIN_ENTRY:    return "PIN_ENTRY";
        case FSM_VERIFY_LOCAL: return "VERIFY_LOCAL";
        case FSM_AGENT_WAIT:   return "AGENT_WAIT";
        case FSM_OTP_ENTRY:    return "OTP_ENTRY";
        case FSM_UNLOCKED:     return "UNLOCKED";
        case FSM_DENIED:       return "DENIED";
        case FSM_LOCKOUT:      return "LOCKOUT";
        case FSM_SAFE_FAULT:   return "SAFE_FAULT";
        default:               return "UNKNOWN";
    }
}

FsmState fsm_get_state(void) {
    return g_fsm.state;
}

static uint32_t uptime_seconds(uint32_t now_ms) {
    return now_ms / 1000UL;
}

static void scrub_sensitive_buffers(void) {
    security_zero_memory(g_fsm.pin_buf, sizeof(g_fsm.pin_buf));
    security_zero_memory(g_fsm.dt_ms, sizeof(g_fsm.dt_ms));
    security_zero_memory(g_fsm.expected_otp, sizeof(g_fsm.expected_otp));
    security_zero_memory(g_fsm.otp_buf, sizeof(g_fsm.otp_buf));
    g_fsm.pin_len = 0U;
    g_fsm.otp_len = 0U;
}

static void render_masked_input(const char* prefix, uint8_t count, uint8_t max_slots) {
    char line2[17];
    uint8_t pos = 0U;

    while (prefix[pos] != '\0' && pos < 10U) {
        line2[pos] = prefix[pos];
        pos++;
    }
    for (uint8_t i = 0U; i < max_slots && pos < 16U; i++) {
        line2[pos++] = (i < count) ? '*' : '_';
    }
    line2[pos] = '\0';

    if (g_fsm.state == FSM_OTP_ENTRY) {
        lcd_set_lines("CADENCE ALERT!", line2);
    } else {
        lcd_set_lines("ENTER PIN (#=OK)", line2);
    }
}

static void transition_to(FsmState next_state, uint32_t now_ms) {
    g_fsm.state = next_state;
    g_fsm.state_enter_ms = now_ms;
    g_fsm.last_lcd_sec = 0xFFFFFFFFUL;

    // Hard safety invariant: Relay may ONLY be energized in FSM_UNLOCKED
    if (next_state != FSM_UNLOCKED) {
        door_relay_set(false);
    }

    switch (next_state) {
        case FSM_IDLE:
            scrub_sensitive_buffers();
            while (keypad_pop_key() != '\0') {} // Flush stray keys
            lcd_set_lines("LOCKED / READY", "PIN: ____ (#=OK)");
            break;

        case FSM_PIN_ENTRY:
            render_masked_input("PIN: ", g_fsm.pin_len, MAX_PIN_LEN);
            break;

        case FSM_AGENT_WAIT:
            lcd_set_lines("PIN HASH OK", "AI Sentry Check");
            break;

        case FSM_OTP_ENTRY:
            render_masked_input("OTP: ", 0U, OTP_LEN);
            break;

        case FSM_UNLOCKED:
            door_relay_set(true);
            lcd_set_lines("ACCESS GRANTED", "Door Open: 5s");
            break;

        case FSM_DENIED:
            lcd_set_lines(g_fsm.deny_line1, g_fsm.deny_line2);
            break;

        case FSM_SAFE_FAULT:
            scrub_sensitive_buffers();
            g_fsm.last_aux_tick_ms = now_ms;
            lcd_set_lines("FAULT: I2C/MEM", "FAIL-SAFE LOCKED");
            uart_send_event_notice("HW_FAULT_I2C", 1);
            break;

        default:
            break;
    }
}

static void enter_denied(const char* l1, const char* l2, uint16_t beep_ms, uint32_t now_ms) {
    strncpy(g_fsm.deny_line1, l1, 16);
    g_fsm.deny_line1[16] = '\0';
    strncpy(g_fsm.deny_line2, l2, 16);
    g_fsm.deny_line2[16] = '\0';
    buzzer_beep(beep_ms, now_ms);
    transition_to(FSM_DENIED, now_ms);
}

static void start_tier_lockout(uint8_t tier, uint32_t override_sec, uint32_t now_ms) {
    uint32_t lock_sec = (override_sec > 0UL) ? override_sec : fsm_compute_lockout_sec(tier);
    g_fsm.lockout_duration_ms = lock_sec * 1000UL;
    buzzer_beep(800U, now_ms);
    uart_send_event_notice("LOCKOUT_SEC", (int32_t)lock_sec);
    transition_to(FSM_LOCKOUT, now_ms);
}

void fsm_init(uint32_t now_ms) {
    memset(&g_fsm, 0, sizeof(g_fsm));
    door_relay_set(false);
    g_fsm.state = FSM_BOOT;
    g_fsm.state_enter_ms = now_ms;
}

// ---- Main Non-Blocking State Machine Step (Every 20 ms) --------------------
void fsm_update_task(uint32_t now_ms) {
    // Global Supervisory Safety Guard: immediate Fail-Closed transition on I2C fault
    if (g_fsm.state != FSM_SAFE_FAULT && g_fsm.state != FSM_BOOT && !eeprom_is_healthy()) {
        buzzer_beep(600U, now_ms);
        transition_to(FSM_SAFE_FAULT, now_ms);
        return;
    }

    switch (g_fsm.state) {
        // --------------------------------------------------------------------
        case FSM_BOOT: {
            if (!eeprom_load_auth(&g_fsm.auth)) {
                buzzer_beep(600U, now_ms);
                transition_to(FSM_SAFE_FAULT, now_ms);
                return;
            }

            eeprom_append_audit(EVT_SYSTEM_BOOT, g_fsm.auth.lockout_tier, uptime_seconds(now_ms));

            // Anti-Reset Bypass Invariant: resume unfinished lockout across power cycles
            if (g_fsm.auth.lockout_active != 0U) {
                uint8_t active_tier = (g_fsm.auth.lockout_tier == 0U) ? 1U : g_fsm.auth.lockout_tier;
                start_tier_lockout(active_tier, 0UL, now_ms);
            } else {
                buzzer_beep(80U, now_ms);
                transition_to(FSM_IDLE, now_ms);
            }
            break;
        }

        // --------------------------------------------------------------------
        case FSM_IDLE: {
            char key = keypad_pop_key();
            if (key >= '0' && key <= '9') {
                g_fsm.pin_buf[0] = key;
                g_fsm.pin_len = 1U;
                g_fsm.last_key_ms = now_ms;
                buzzer_beep(40U, now_ms);
                transition_to(FSM_PIN_ENTRY, now_ms);
            }
            break;
        }

        // --------------------------------------------------------------------
        case FSM_PIN_ENTRY: {
            // Inactivity timeout guard (10s)
            if ((now_ms - g_fsm.last_key_ms) >= PIN_INPUT_TIMEOUT_MS) {
                enter_denied("INPUT TIMEOUT", "Buffer Cleared", 150U, now_ms);
                return;
            }

            char key = keypad_pop_key();
            if (key == '\0') {
                break;
            }

            if (key == '*') {
                buzzer_beep(80U, now_ms);
                transition_to(FSM_IDLE, now_ms);
            } else if (key >= '0' && key <= '9') {
                if (g_fsm.pin_len < MAX_PIN_LEN) {
                    uint32_t delta = now_ms - g_fsm.last_key_ms;
                    if (delta > 65535UL) {
                        delta = 65535UL;
                    }
                    g_fsm.dt_ms[g_fsm.pin_len - 1U] = (uint16_t)delta;
                    g_fsm.last_key_ms = now_ms;
                    g_fsm.pin_buf[g_fsm.pin_len++] = key;
                    g_fsm.pin_buf[g_fsm.pin_len] = '\0';

                    buzzer_beep(40U, now_ms);
                    render_masked_input("PIN: ", g_fsm.pin_len, MAX_PIN_LEN);
                } else {
                    // Max 6 digits reached; remind user to press '#'
                    g_fsm.last_key_ms = now_ms;
                    buzzer_beep(120U, now_ms);
                    lcd_set_lines("MAX 6 DIGITS!", "Press # or *");
                }
            } else if (key == '#') {
                if (g_fsm.pin_len < MIN_PIN_LEN) {
                    scrub_sensitive_buffers();
                    enter_denied("INVALID LENGTH", "Use 4-6 Digits", 200U, now_ms);
                } else {
                    transition_to(FSM_VERIFY_LOCAL, now_ms);
                }
            }
            break;
        }

        // --------------------------------------------------------------------
        case FSM_VERIFY_LOCAL: {
            uint8_t entered_len = g_fsm.pin_len;
            g_fsm.last_valid_pin_len = entered_len;

            // Compute salted 32-bit digest and immediately wipe plaintext PIN
            uint32_t candidate_hash = security_hash_pin(
                g_fsm.pin_buf, entered_len, SYSTEM_HASH_SALT
            );
            security_zero_memory(g_fsm.pin_buf, sizeof(g_fsm.pin_buf));
            g_fsm.pin_len = 0U;

            bool matched = security_hash_equal(candidate_hash, g_fsm.auth.pin_hash);

            if (!matched) {
                security_zero_memory(g_fsm.dt_ms, sizeof(g_fsm.dt_ms));
                g_fsm.auth.fail_count++;

                if (g_fsm.auth.fail_count >= MAX_FAILED_ATTEMPTS) {
                    g_fsm.auth.fail_count = 0U;
                    if (g_fsm.auth.lockout_tier < MAX_LOCKOUT_TIER) {
                        g_fsm.auth.lockout_tier++;
                    }
                    g_fsm.auth.lockout_active = 1U;

                    if (!eeprom_save_auth(&g_fsm.auth)) {
                        transition_to(FSM_SAFE_FAULT, now_ms);
                        return;
                    }
                    eeprom_append_audit(EVT_LOCKOUT_START, g_fsm.auth.lockout_tier, uptime_seconds(now_ms));
                    start_tier_lockout(g_fsm.auth.lockout_tier, 0UL, now_ms);
                } else {
                    if (!eeprom_save_auth(&g_fsm.auth)) {
                        transition_to(FSM_SAFE_FAULT, now_ms);
                        return;
                    }
                    eeprom_append_audit(EVT_PIN_WRONG, g_fsm.auth.fail_count, uptime_seconds(now_ms));
                    uart_send_event_notice("PIN_WRONG", (int32_t)g_fsm.auth.fail_count);

                    char msg2[17];
                    snprintf(msg2, sizeof(msg2), "Attempt %u of %u",
                             (unsigned)g_fsm.auth.fail_count, (unsigned)MAX_FAILED_ATTEMPTS);
                    enter_denied("ACCESS DENIED", msg2, 300U, now_ms);
                }
            } else {
                // Local hash verified -> transmit keystroke biometrics to Host AI Sentry
                uart_clear_pending_decision();
                uart_send_auth_telemetry(
                    g_fsm.dt_ms,
                    (uint8_t)(entered_len - 1U),
                    entered_len,
                    g_fsm.auth.fail_count,
                    g_fsm.auth.lockout_tier
                );
                security_zero_memory(g_fsm.dt_ms, sizeof(g_fsm.dt_ms));
                transition_to(FSM_AGENT_WAIT, now_ms);
            }
            break;
        }

        // --------------------------------------------------------------------
        case FSM_AGENT_WAIT: {
            AgentDecision decision;
            if (uart_pop_agent_decision(&decision)) {
                if (decision.type == AGENT_CMD_GRANT) {
                    g_fsm.auth.fail_count = 0U;
                    g_fsm.auth.lockout_tier = 0U;
                    g_fsm.auth.lockout_active = 0U;
                    if (!eeprom_save_auth(&g_fsm.auth)) {
                        transition_to(FSM_SAFE_FAULT, now_ms);
                        return;
                    }
                    eeprom_append_audit(EVT_ACCESS_GRANTED, g_fsm.last_valid_pin_len, uptime_seconds(now_ms));
                    buzzer_beep(120U, now_ms);
                    transition_to(FSM_UNLOCKED, now_ms);
                    return;
                }

                if (decision.type == AGENT_CMD_OTP) {
                    memcpy(g_fsm.expected_otp, decision.otp_code, OTP_LEN);
                    g_fsm.expected_otp[OTP_LEN] = '\0';
                    g_fsm.otp_len = 0U;
                    g_fsm.last_key_ms = now_ms;
                    while (keypad_pop_key() != '\0') {}

                    eeprom_append_audit(EVT_OTP_CHALLENGE, 0U, uptime_seconds(now_ms));
                    buzzer_beep(160U, now_ms);
                    transition_to(FSM_OTP_ENTRY, now_ms);
                    return;
                }

                if (decision.type == AGENT_CMD_LOCKOUT) {
                    if (g_fsm.auth.lockout_tier < MAX_LOCKOUT_TIER) {
                        g_fsm.auth.lockout_tier++;
                    }
                    g_fsm.auth.lockout_active = 1U;
                    eeprom_save_auth(&g_fsm.auth);
                    eeprom_append_audit(EVT_AGENT_FORCE_LOCK, g_fsm.auth.lockout_tier, uptime_seconds(now_ms));
                    uint32_t sec = (decision.lockout_sec >= 10U) ? decision.lockout_sec : BASE_LOCKOUT_SEC;
                    start_tier_lockout(g_fsm.auth.lockout_tier, sec, now_ms);
                    return;
                }
            }

            // High-Security Fail-Closed Invariant: Deny unlock if AI Agent does not respond
            if ((now_ms - g_fsm.state_enter_ms) >= AGENT_WAIT_TIMEOUT_MS) {
                eeprom_append_audit(EVT_AGENT_TIMEOUT_DENY, 0U, uptime_seconds(now_ms));
                enter_denied("SENTRY OFFLINE", "Fail-Closed Lock", 450U, now_ms);
            }
            break;
        }

        // --------------------------------------------------------------------
        case FSM_OTP_ENTRY: {
            if ((now_ms - g_fsm.state_enter_ms) >= OTP_INPUT_TIMEOUT_MS) {
                scrub_sensitive_buffers();
                eeprom_append_audit(EVT_OTP_FAILED, 0U, uptime_seconds(now_ms));
                uart_send_event_notice("OTP_TIMEOUT", 1);
                enter_denied("OTP EXPIRED!", "Access Denied", 400U, now_ms);
                return;
            }

            char key = keypad_pop_key();
            if (key == '\0') {
                break;
            }

            if (key == '*') {
                security_zero_memory(g_fsm.otp_buf, sizeof(g_fsm.otp_buf));
                g_fsm.otp_len = 0U;
                buzzer_beep(80U, now_ms);
                render_masked_input("OTP: ", 0U, OTP_LEN);
            } else if (key >= '0' && key <= '9') {
                if (g_fsm.otp_len < OTP_LEN) {
                    g_fsm.otp_buf[g_fsm.otp_len++] = key;
                    g_fsm.otp_buf[g_fsm.otp_len] = '\0';
                    buzzer_beep(40U, now_ms);
                    render_masked_input("OTP: ", g_fsm.otp_len, OTP_LEN);
                } else {
                    buzzer_beep(100U, now_ms);
                    lcd_set_lines("4 DIGITS ENTERED", "Press # to Check");
                }
            } else if (key == '#') {
                if (g_fsm.otp_len < OTP_LEN) {
                    buzzer_beep(150U, now_ms);
                    lcd_set_lines("NEED 4-DIGIT OTP", "Keep Typing...");
                } else {
                    bool otp_ok = security_const_time_str_eq(
                        g_fsm.otp_buf, g_fsm.expected_otp, OTP_LEN
                    );
                    scrub_sensitive_buffers();

                    if (otp_ok) {
                        g_fsm.auth.fail_count = 0U;
                        g_fsm.auth.lockout_tier = 0U;
                        g_fsm.auth.lockout_active = 0U;
                        if (!eeprom_save_auth(&g_fsm.auth)) {
                            transition_to(FSM_SAFE_FAULT, now_ms);
                            return;
                        }
                        eeprom_append_audit(EVT_OTP_GRANTED, 1U, uptime_seconds(now_ms));
                        uart_send_event_notice("OTP_GRANTED", 1);
                        buzzer_beep(120U, now_ms);
                        transition_to(FSM_UNLOCKED, now_ms);
                    } else {
                        if (g_fsm.auth.lockout_tier < MAX_LOCKOUT_TIER) {
                            g_fsm.auth.lockout_tier++;
                        }
                        g_fsm.auth.lockout_active = 1U;
                        if (!eeprom_save_auth(&g_fsm.auth)) {
                            transition_to(FSM_SAFE_FAULT, now_ms);
                            return;
                        }
                        eeprom_append_audit(EVT_OTP_FAILED, g_fsm.auth.lockout_tier, uptime_seconds(now_ms));
                        uart_send_event_notice("OTP_FAILED", (int32_t)g_fsm.auth.lockout_tier);
                        start_tier_lockout(g_fsm.auth.lockout_tier, 0UL, now_ms);
                    }
                }
            }
            break;
        }

        // --------------------------------------------------------------------
        case FSM_UNLOCKED: {
            uint32_t elapsed = now_ms - g_fsm.state_enter_ms;
            if (elapsed >= DOOR_UNLOCK_DURATION_MS) {
                door_relay_set(false);
                buzzer_beep(60U, now_ms);
                transition_to(FSM_IDLE, now_ms);
                return;
            }

            uint32_t rem_sec = (DOOR_UNLOCK_DURATION_MS - elapsed + 999UL) / 1000UL;
            if (rem_sec != g_fsm.last_lcd_sec) {
                g_fsm.last_lcd_sec = rem_sec;
                char line2[17];
                snprintf(line2, sizeof(line2), "Closing in %lus", (unsigned long)rem_sec);
                lcd_set_lines("ACCESS GRANTED", line2);
            }
            break;
        }

        // --------------------------------------------------------------------
        case FSM_DENIED: {
            if ((now_ms - g_fsm.state_enter_ms) >= DENIED_FEEDBACK_MS) {
                transition_to(FSM_IDLE, now_ms);
            }
            break;
        }

        // --------------------------------------------------------------------
        case FSM_LOCKOUT: {
            // Discard any brute-force keypresses while locked out
            while (keypad_pop_key() != '\0') {}

            uint32_t elapsed = now_ms - g_fsm.state_enter_ms;
            if (elapsed >= g_fsm.lockout_duration_ms) {
                g_fsm.auth.lockout_active = 0U;
                if (!eeprom_save_auth(&g_fsm.auth)) {
                    transition_to(FSM_SAFE_FAULT, now_ms);
                    return;
                }
                eeprom_append_audit(EVT_LOCKOUT_END, g_fsm.auth.lockout_tier, uptime_seconds(now_ms));
                uart_send_event_notice("LOCKOUT_END", (int32_t)g_fsm.auth.lockout_tier);
                buzzer_beep(100U, now_ms);
                transition_to(FSM_IDLE, now_ms);
                return;
            }

            uint32_t rem_sec = (g_fsm.lockout_duration_ms - elapsed + 999UL) / 1000UL;
            if (rem_sec != g_fsm.last_lcd_sec) {
                g_fsm.last_lcd_sec = rem_sec;
                char l1[17];
                char l2[17];
                snprintf(l1, sizeof(l1), "LOCKED [Tier %u]",
                         (unsigned)(g_fsm.auth.lockout_tier % 10U));
                snprintf(l2, sizeof(l2), "Wait: %lus", (unsigned long)rem_sec);
                lcd_set_lines(l1, l2);
            }
            break;
        }

        // --------------------------------------------------------------------
        case FSM_SAFE_FAULT: {
            door_relay_set(false);
            while (keypad_pop_key() != '\0') {}

            // Periodic 1s recovery probe & 2s warning chirp
            if ((now_ms - g_fsm.last_aux_tick_ms) >= 1000UL) {
                g_fsm.last_aux_tick_ms = now_ms;
                buzzer_beep(70U, now_ms);

                if (eeprom_probe_recovery()) {
                    eeprom_append_audit(EVT_HW_RECOVERED, 1U, uptime_seconds(now_ms));
                    uart_send_event_notice("HW_RECOVERED", 1);
                    transition_to(FSM_BOOT, now_ms);
                }
            }
            break;
        }
    }
}
