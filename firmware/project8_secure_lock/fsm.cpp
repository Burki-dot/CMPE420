#include "fsm.h"
#include "security_hash.h"
#include <stdio.h>
#include <string.h>

static FsmContext g_fsm;
static bool       g_wdt_reset_logged = false; // WDT_RESET goes into the log once per boot

// ---- Internal Helper Prototypes --------------------------------------------
static void transition_to(FsmState next_state, uint32_t now_ms);
static void enter_denied(fstr_t l1, const char* l2, uint16_t beep_ms, uint32_t now_ms);
static void start_tier_lockout(uint8_t tier, uint32_t override_sec, uint32_t now_ms);
static void grant_access(AuditEventType evt, uint8_t detail, uint32_t now_ms);
static void register_failure(AuditEventType evt, fstr_t notice,
                             fstr_t deny_l1, uint32_t now_ms);
static void leave_emergency(uint32_t now_ms);
static void track_agent_link(uint32_t now_ms);
static void scrub_sensitive_buffers(void);
static void render_masked_input(fstr_t prefix, uint8_t count, uint8_t max_slots);
static uint32_t uptime_seconds(uint32_t now_ms);

// ---- Mathematical Exponential Back-off Law ---------------------------------
//   T_lock(k) = min(30 * 2^(k-1), 900) seconds
uint32_t fsm_compute_lockout_sec(uint8_t tier) {
    if (tier == 0U) {
        return BASE_LOCKOUT_SEC;
    }
    uint8_t clamped = (tier > MAX_LOCKOUT_TIER) ? MAX_LOCKOUT_TIER : tier;
    uint32_t sec = BASE_LOCKOUT_SEC * (1UL << (clamped - 1U));
    return (sec > MAX_LOCKOUT_SEC) ? MAX_LOCKOUT_SEC : sec;
}

NO_SWITCH_TABLE fstr_t fsm_get_state_name(FsmState st) {
    switch (st) {
        case FSM_BOOT:         return FS("BOOT");
        case FSM_IDLE:         return FS("IDLE");
        case FSM_PIN_ENTRY:    return FS("PIN_ENTRY");
        case FSM_VERIFY_LOCAL: return FS("VERIFY_LOCAL");
        case FSM_AGENT_WAIT:   return FS("AGENT_WAIT");
        case FSM_OTP_ENTRY:    return FS("OTP_ENTRY");
        case FSM_UNLOCKED:     return FS("UNLOCKED");
        case FSM_DENIED:       return FS("DENIED");
        case FSM_LOCKOUT:      return FS("LOCKOUT");
        case FSM_SAFE_FAULT:   return FS("SAFE_FAULT");
        case FSM_EMERGENCY:    return FS("EMERGENCY");
        default:               return FS("UNKNOWN");
    }
}

FsmState fsm_get_state(void) {
    return g_fsm.state;
}

uint8_t fsm_get_lockout_tier(void) {
    return g_fsm.auth.lockout_tier;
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

static void render_masked_input(fstr_t prefix, uint8_t count, uint8_t max_slots) {
    char line2[17];
    uint8_t pos = 0U;

    while (FS_CHAR(prefix, pos) != '\0' && pos < 10U) {
        line2[pos] = FS_CHAR(prefix, pos);
        pos++;
    }
    for (uint8_t i = 0U; i < max_slots && pos < 16U; i++) {
        line2[pos++] = (i < count) ? '*' : '_';
    }
    line2[pos] = '\0';

    if (g_fsm.state == FSM_OTP_ENTRY) {
        lcd_set_lines(FS("CADENCE ALERT!"), line2);
    } else {
        lcd_set_lines(FS("ENTER PIN (#=OK)"), line2);
    }
}

static void transition_to(FsmState next_state, uint32_t now_ms) {
    g_fsm.state = next_state;
    g_fsm.state_enter_ms = now_ms;
    g_fsm.last_lcd_sec = 0xFFFFFFFFUL;

    // Hard safety invariant I1: relay may ONLY be energized in UNLOCKED or
    // EMERGENCY (fail-safe egress). Every other state forces it off.
    if (next_state != FSM_UNLOCKED && next_state != FSM_EMERGENCY) {
        door_relay_set(false);
    }

    switch (next_state) {
        case FSM_IDLE:
            scrub_sensitive_buffers();
            while (keypad_pop_key() != '\0') {} // Flush stray keys
            lcd_set_lines(FS("LOCKED / READY"), FS("PIN: ____ (#=OK)"));
            break;

        case FSM_PIN_ENTRY:
            render_masked_input(FS("PIN: "), g_fsm.pin_len, MAX_PIN_LEN);
            break;

        case FSM_AGENT_WAIT:
            lcd_set_lines(FS("PIN HASH OK"), FS("AI Sentry Check"));
            break;

        case FSM_OTP_ENTRY:
            render_masked_input(FS("OTP: "), 0U, OTP_LEN);
            break;

        case FSM_UNLOCKED:
            door_relay_set(true);
            lcd_set_lines(FS("ACCESS GRANTED"), FS("Door Open: 5s"));
            break;

        // FSM_DENIED: enter_denied() draws the denial text right after the
        // transition, straight into the LCD driver's own line buffer.

        case FSM_SAFE_FAULT:
            scrub_sensitive_buffers();
            g_fsm.last_aux_tick_ms = now_ms;
            lcd_set_lines(FS("FAULT: I2C/MEM"), FS("FAIL-SAFE LOCKED"));
            uart_send_event_notice(FS("HW_FAULT_I2C"), 1);
            break;

        case FSM_EMERGENCY:
            scrub_sensitive_buffers();
            door_relay_set(true);
            lcd_set_lines(FS("EMERGENCY EXIT"), FS("Door Open"));
            break;

        default:
            break;
    }
}

// The denial text goes straight to the LCD driver, which already buffers both
// lines, so the FSM keeps no copy of it (saves 34 bytes of SRAM).
static void enter_denied(fstr_t l1, const char* l2, uint16_t beep_ms, uint32_t now_ms) {
    buzzer_beep(beep_ms, now_ms);
    transition_to(FSM_DENIED, now_ms);
    lcd_set_lines(l1, l2);
}

#ifdef __AVR__
// Both denial lines are fixed text kept in flash (on the PC fstr_t is const char*)
static void enter_denied(fstr_t l1, fstr_t l2, uint16_t beep_ms, uint32_t now_ms) {
    buzzer_beep(beep_ms, now_ms);
    transition_to(FSM_DENIED, now_ms);
    lcd_set_lines(l1, l2);
}
#endif

// override_sec > 0 is a duration requested by the AI agent. The caller has
// already applied max(formula, request); everything is capped at 900 s.
static void start_tier_lockout(uint8_t tier, uint32_t override_sec, uint32_t now_ms) {
    uint32_t lock_sec = (override_sec > 0UL) ? override_sec : fsm_compute_lockout_sec(tier);
    if (lock_sec > MAX_LOCKOUT_SEC) {
        lock_sec = MAX_LOCKOUT_SEC;
    }
    g_fsm.lockout_duration_ms = lock_sec * 1000UL;
    buzzer_beep(800U, now_ms);
    uart_send_event_notice(FS("LOCKOUT_SEC"), (int32_t)lock_sec);
    transition_to(FSM_LOCKOUT, now_ms);
}

// Correct credentials: clear the failure history and open the door for 5 s.
static void grant_access(AuditEventType evt, uint8_t detail, uint32_t now_ms) {
    g_fsm.auth.fail_count = 0U;
    g_fsm.auth.lockout_tier = 0U;
    g_fsm.auth.lockout_active = 0U;
    if (!eeprom_save_auth(&g_fsm.auth)) {
        transition_to(FSM_SAFE_FAULT, now_ms);
        return;
    }
    eeprom_append_audit(evt, detail, uptime_seconds(now_ms));
    buzzer_beep(120U, now_ms);
    transition_to(FSM_UNLOCKED, now_ms);
}

// One failed attempt (wrong PIN, wrong OTP or expired OTP). The 3rd failure
// in a row starts the next exponential lockout tier.
static void register_failure(AuditEventType evt, fstr_t notice,
                             fstr_t deny_l1, uint32_t now_ms) {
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
        return;
    }

    if (!eeprom_save_auth(&g_fsm.auth)) {
        transition_to(FSM_SAFE_FAULT, now_ms);
        return;
    }
    eeprom_append_audit(evt, g_fsm.auth.fail_count, uptime_seconds(now_ms));
    uart_send_event_notice(notice, (int32_t)g_fsm.auth.fail_count);

    char msg2[17];
    SNPRINTF_FS(msg2, sizeof(msg2), "Attempt %u of %u",
             (unsigned)g_fsm.auth.fail_count, (unsigned)MAX_FAILED_ATTEMPTS);
    enter_denied(deny_l1, msg2, 300U, now_ms);
}

// The exit button must never cancel a lockout: after the egress window the
// FSM goes back to the lockout (or re-runs BOOT if the state is unknown).
static void leave_emergency(uint32_t now_ms) {
    if (!g_fsm.auth_loaded) {
        transition_to(FSM_BOOT, now_ms);
    } else if (g_fsm.auth.lockout_active != 0U) {
        uint8_t active_tier = (g_fsm.auth.lockout_tier == 0U) ? 1U : g_fsm.auth.lockout_tier;
        start_tier_lockout(active_tier, 0UL, now_ms);
    } else {
        transition_to(FSM_IDLE, now_ms);
    }
}

// Logs every change of the agent link. When the agent is offline the lock
// keeps running on the base PIN + lockout rules alone (graceful degradation).
static void track_agent_link(uint32_t now_ms) {
    bool online = uart_agent_online(now_ms);
    if (online == g_fsm.agent_online) {
        return;
    }
    g_fsm.agent_online = online;
    eeprom_append_audit(online ? EVT_AGENT_ONLINE : EVT_AGENT_OFFLINE, 0U, uptime_seconds(now_ms));
    uart_send_event_notice(online ? FS("AGENT_ONLINE") : FS("AGENT_OFFLINE"), 0);
}

void fsm_init(uint32_t now_ms) {
    memset(&g_fsm, 0, sizeof(g_fsm));
    door_relay_set(false);
    g_fsm.state = FSM_BOOT;
    g_fsm.state_enter_ms = now_ms;
}

// ---- Main Non-Blocking State Machine Step (Every 20 ms) --------------------
void fsm_update_task(uint32_t now_ms) {
    // Supervisory guard 1: exit button -> fail-safe egress from any state.
    // (Not during BOOT: the persisted lockout state is not loaded yet; the
    // request stays pending and is served on the next step.)
    if (g_fsm.state != FSM_BOOT && safety_exit_requested()) {
        if (g_fsm.state == FSM_EMERGENCY) {
            g_fsm.state_enter_ms = now_ms; // Pressed again: extend the window
        } else {
            eeprom_append_audit(EVT_EMERGENCY_EXIT, (uint8_t)g_fsm.state, uptime_seconds(now_ms));
            uart_send_event_notice(FS("EMERGENCY_EXIT"), 1);
            buzzer_beep(200U, now_ms);
            transition_to(FSM_EMERGENCY, now_ms);
        }
        return;
    }

    // Supervisory guard 2: immediate fail-safe transition on I2C/EEPROM fault
    if (g_fsm.state != FSM_SAFE_FAULT && g_fsm.state != FSM_BOOT &&
        g_fsm.state != FSM_EMERGENCY && !eeprom_is_healthy()) {
        buzzer_beep(600U, now_ms);
        transition_to(FSM_SAFE_FAULT, now_ms);
        return;
    }

    // Bonus link supervision (never blocks the base rules)
    track_agent_link(now_ms);

    switch (g_fsm.state) {
        // --------------------------------------------------------------------
        case FSM_BOOT: {
            if (!eeprom_load_auth(&g_fsm.auth)) {
                buzzer_beep(600U, now_ms);
                transition_to(FSM_SAFE_FAULT, now_ms);
                return;
            }
            g_fsm.auth_loaded = true;

            eeprom_append_audit(EVT_SYSTEM_BOOT, g_fsm.auth.lockout_tier, uptime_seconds(now_ms));

            // Test T11: record a watchdog reset in the audit log (Ata's safety
            // module read MCUSR at boot). Only once, even if BOOT runs again
            // after a SAFE_FAULT recovery.
            if (!g_wdt_reset_logged && safety_was_wdt_reset()) {
                g_wdt_reset_logged = true;
                eeprom_append_audit(EVT_WDT_RESET, 1U, uptime_seconds(now_ms));
            }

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
            uint32_t press_ms = now_ms;
            char key = keypad_pop_key_timed(&press_ms);
            if (key >= '0' && key <= '9') {
                g_fsm.pin_buf[0] = key;
                g_fsm.pin_len = 1U;
                g_fsm.last_key_ms = press_ms;
                buzzer_beep(40U, now_ms);
                transition_to(FSM_PIN_ENTRY, now_ms);
            }
            break;
        }

        // --------------------------------------------------------------------
        case FSM_PIN_ENTRY: {
            // Inactivity timeout guard (10s)
            if ((now_ms - g_fsm.last_key_ms) >= PIN_INPUT_TIMEOUT_MS) {
                enter_denied(FS("INPUT TIMEOUT"), FS("Buffer Cleared"), 150U, now_ms);
                return;
            }

            uint32_t press_ms = now_ms;
            char key = keypad_pop_key_timed(&press_ms);
            if (key == '\0') {
                break;
            }

            if (key == '*') {
                buzzer_beep(80U, now_ms);
                transition_to(FSM_IDLE, now_ms);
            } else if (key >= '0' && key <= '9') {
                if (g_fsm.pin_len < MAX_PIN_LEN) {
                    // Cadence uses the driver's debounced press time, not the
                    // 20 ms FSM tick, so dt has 5 ms resolution
                    uint32_t delta = press_ms - g_fsm.last_key_ms;
                    if (delta > 65535UL) {
                        delta = 65535UL;
                    }
                    g_fsm.dt_ms[g_fsm.pin_len - 1U] = (uint16_t)delta;
                    g_fsm.last_key_ms = press_ms;
                    g_fsm.pin_buf[g_fsm.pin_len++] = key;
                    g_fsm.pin_buf[g_fsm.pin_len] = '\0';

                    buzzer_beep(40U, now_ms);
                    render_masked_input(FS("PIN: "), g_fsm.pin_len, MAX_PIN_LEN);
                } else {
                    // Max 6 digits reached; remind user to press '#'
                    g_fsm.last_key_ms = now_ms;
                    buzzer_beep(120U, now_ms);
                    lcd_set_lines(FS("MAX 6 DIGITS!"), FS("Press # or *"));
                }
            } else if (key == '#') {
                if (g_fsm.pin_len < MIN_PIN_LEN) {
                    scrub_sensitive_buffers();
                    enter_denied(FS("INVALID LENGTH"), FS("Use 4-6 Digits"), 200U, now_ms);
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

            // Salted SHA-256 digest, then immediately wipe the plaintext PIN (I5)
            uint8_t candidate_hash[PIN_HASH_LEN];
            security_hash_pin(g_fsm.pin_buf, entered_len, SYSTEM_HASH_SALT, candidate_hash);
            security_zero_memory(g_fsm.pin_buf, sizeof(g_fsm.pin_buf));
            g_fsm.pin_len = 0U;

            bool matched = security_hash_equal(candidate_hash, g_fsm.auth.pin_hash);
            security_zero_memory(candidate_hash, sizeof(candidate_hash));

            if (!matched) {
                security_zero_memory(g_fsm.dt_ms, sizeof(g_fsm.dt_ms));
                register_failure(EVT_PIN_WRONG, FS("PIN_WRONG"), FS("ACCESS DENIED"), now_ms);
            } else if (!g_fsm.agent_online) {
                // Base project: the agent is optional. Offline -> PIN alone decides.
                security_zero_memory(g_fsm.dt_ms, sizeof(g_fsm.dt_ms));
                grant_access(EVT_ACCESS_GRANTED, entered_len, now_ms);
            } else {
                // Bonus: send keystroke timing (never the digits) to the AI Sentry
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
        // The PIN is already verified here. The agent can only object
        // (OTP or LOCKOUT); it can never open the door by itself (I6).
        case FSM_AGENT_WAIT: {
            AgentDecision decision;
            if (uart_pop_agent_decision(&decision)) {
                if (decision.type == AGENT_CMD_ALLOW) {
                    grant_access(EVT_ACCESS_GRANTED, g_fsm.last_valid_pin_len, now_ms);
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
                    if (!eeprom_save_auth(&g_fsm.auth)) {
                        transition_to(FSM_SAFE_FAULT, now_ms);
                        return;
                    }
                    eeprom_append_audit(EVT_AGENT_FORCE_LOCK, g_fsm.auth.lockout_tier, uptime_seconds(now_ms));

                    // Agent may only lengthen a lockout: max(formula, request)
                    uint32_t sec = fsm_compute_lockout_sec(g_fsm.auth.lockout_tier);
                    if ((uint32_t)decision.lockout_sec > sec) {
                        sec = decision.lockout_sec;
                    }
                    start_tier_lockout(g_fsm.auth.lockout_tier, sec, now_ms);
                    return;
                }
            }

            // Agent silent or dropped offline: it did not object, so the
            // correct PIN alone grants access (base rules keep working).
            if (!g_fsm.agent_online ||
                (now_ms - g_fsm.state_enter_ms) >= AGENT_DECISION_TIMEOUT_MS) {
                uart_send_event_notice(FS("AGENT_SILENT"), 0);
                grant_access(EVT_ACCESS_GRANTED, g_fsm.last_valid_pin_len, now_ms);
            }
            break;
        }

        // --------------------------------------------------------------------
        case FSM_OTP_ENTRY: {
            if ((now_ms - g_fsm.state_enter_ms) >= OTP_INPUT_TIMEOUT_MS) {
                scrub_sensitive_buffers();
                register_failure(EVT_OTP_FAILED, FS("OTP_TIMEOUT"), FS("OTP EXPIRED!"), now_ms);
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
                render_masked_input(FS("OTP: "), 0U, OTP_LEN);
            } else if (key >= '0' && key <= '9') {
                if (g_fsm.otp_len < OTP_LEN) {
                    g_fsm.otp_buf[g_fsm.otp_len++] = key;
                    g_fsm.otp_buf[g_fsm.otp_len] = '\0';
                    buzzer_beep(40U, now_ms);
                    render_masked_input(FS("OTP: "), g_fsm.otp_len, OTP_LEN);
                } else {
                    buzzer_beep(100U, now_ms);
                    lcd_set_lines(FS("4 DIGITS ENTERED"), FS("Press # to Check"));
                }
            } else if (key == '#') {
                if (g_fsm.otp_len < OTP_LEN) {
                    buzzer_beep(150U, now_ms);
                    lcd_set_lines(FS("NEED 4-DIGIT OTP"), FS("Keep Typing..."));
                } else {
                    bool otp_ok = security_const_time_str_eq(
                        g_fsm.otp_buf, g_fsm.expected_otp, OTP_LEN
                    );
                    scrub_sensitive_buffers();

                    if (otp_ok) {
                        uart_send_event_notice(FS("OTP_GRANTED"), 1);
                        grant_access(EVT_OTP_GRANTED, 1U, now_ms);
                    } else {
                        // A wrong OTP counts as one failed attempt (3 -> lockout)
                        register_failure(EVT_OTP_FAILED, FS("OTP_FAILED"), FS("WRONG OTP"), now_ms);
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
                SNPRINTF_FS(line2, sizeof(line2), "Closing in %lus", (unsigned long)rem_sec);
                lcd_set_lines(FS("ACCESS GRANTED"), line2);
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
            // Discard any brute-force keypresses while locked out (I3)
            while (keypad_pop_key() != '\0') {}

            uint32_t elapsed = now_ms - g_fsm.state_enter_ms;
            if (elapsed >= g_fsm.lockout_duration_ms) {
                g_fsm.auth.lockout_active = 0U;
                if (!eeprom_save_auth(&g_fsm.auth)) {
                    transition_to(FSM_SAFE_FAULT, now_ms);
                    return;
                }
                eeprom_append_audit(EVT_LOCKOUT_END, g_fsm.auth.lockout_tier, uptime_seconds(now_ms));
                uart_send_event_notice(FS("LOCKOUT_END"), (int32_t)g_fsm.auth.lockout_tier);
                buzzer_beep(100U, now_ms);
                transition_to(FSM_IDLE, now_ms);
                return;
            }

            uint32_t rem_sec = (g_fsm.lockout_duration_ms - elapsed + 999UL) / 1000UL;
            if (rem_sec != g_fsm.last_lcd_sec) {
                g_fsm.last_lcd_sec = rem_sec;
                char l1[17];
                char l2[17];
                SNPRINTF_FS(l1, sizeof(l1), "LOCKED [Tier %u]",
                         (unsigned)(g_fsm.auth.lockout_tier % 10U));
                SNPRINTF_FS(l2, sizeof(l2), "Wait: %lus", (unsigned long)rem_sec);
                lcd_set_lines(l1, l2);
            }
            break;
        }

        // --------------------------------------------------------------------
        case FSM_SAFE_FAULT: {
            door_relay_set(false);
            while (keypad_pop_key() != '\0') {}

            // Periodic 1s recovery probe & warning chirp
            if ((now_ms - g_fsm.last_aux_tick_ms) >= 1000UL) {
                g_fsm.last_aux_tick_ms = now_ms;
                buzzer_beep(70U, now_ms);

                if (eeprom_probe_recovery()) {
                    eeprom_append_audit(EVT_HW_RECOVERED, 1U, uptime_seconds(now_ms));
                    uart_send_event_notice(FS("HW_RECOVERED"), 1);
                    transition_to(FSM_BOOT, now_ms);
                }
            }
            break;
        }

        // --------------------------------------------------------------------
        case FSM_EMERGENCY: {
            while (keypad_pop_key() != '\0') {}
            // Re-arm the relay driver's hard auto-off timer every tick: egress
            // stays open for the whole window, while UNLOCKED (set once) is
            // still cut off by the driver after 5 s even if the FSM hangs.
            door_relay_set(true);

            uint32_t elapsed = now_ms - g_fsm.state_enter_ms;
            if (elapsed >= EMERGENCY_HOLD_MS) {
                buzzer_beep(60U, now_ms);
                leave_emergency(now_ms);
                return;
            }

            uint32_t rem_sec = (EMERGENCY_HOLD_MS - elapsed + 999UL) / 1000UL;
            if (rem_sec != g_fsm.last_lcd_sec) {
                g_fsm.last_lcd_sec = rem_sec;
                char line2[17];
                SNPRINTF_FS(line2, sizeof(line2), "Door Open: %lus", (unsigned long)rem_sec);
                lcd_set_lines(FS("EMERGENCY EXIT"), line2);
            }
            break;
        }
    }
}
