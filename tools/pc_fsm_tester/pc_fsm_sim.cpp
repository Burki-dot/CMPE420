// ============================================================================
// Interactive Windows Console Simulator for Student 2's Real TEFSM Code
// Links directly against ../../firmware/project8_secure_lock/fsm.cpp & security_hash.cpp
// Kept outside the Arduino sketch folder so Arduino IDE builds cleanly.
//
//   pc_fsm_sim.exe            -> interactive mode (keyboard drives the keypad)
//   pc_fsm_sim.exe --selftest -> scripted regression tests, exit code 0 = pass
// ============================================================================

#include <conio.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "config.h"
#include "interfaces.h"
#include "security_hash.h"
#include "fsm.h"

// ---- Simulated Hardware State ----------------------------------------------
static AuthStorage  s_eep_auth;
static AuditRecord  s_eep_ring[AUDIT_LOG_CAPACITY];
static uint8_t      s_eep_head  = 0;
static uint8_t      s_eep_count = 0;
static bool         s_eep_ok    = true;

static bool         s_relay     = false;
static char         s_lcd1[17]  = "";
static char         s_lcd2[17]  = "";
static bool         s_ui_dirty  = true;
static bool         s_quiet     = false;   // selftest: suppress chatter

static char         s_key_q[16];
static uint8_t      s_kq_h = 0, s_kq_t = 0;
static AgentDecision s_agent_cmd = {AGENT_CMD_NONE, "", 0};
static bool         s_agent_on  = false;   // simulated heartbeat ACKs
static bool         s_exit_req  = false;   // simulated INT0 exit button

static void render_dashboard(uint32_t now_ms) {
    if (!s_ui_dirty || s_quiet) return;
    s_ui_dirty = false;
    printf("\n+------------------------------------------------------+\n");
    printf("| [t=%6.1fs] FSM=%-12s | RELAY=%-6s | I2C=%-4s |\n",
           now_ms / 1000.0,
           fsm_get_state_name(fsm_get_state()),
           s_relay ? "OPEN!" : "LOCKED",
           s_eep_ok ? "OK" : "FAIL");
    printf("| LCD Line 1: [%-16s]   AGENT=%-7s       |\n", s_lcd1, s_agent_on ? "ONLINE" : "OFFLINE");
    printf("| LCD Line 2: [%-16s]                       |\n", s_lcd2);
    printf("+------------------------------------------------------+\n");
}

// ---- Driver Stubs Linked by fsm.cpp ----------------------------------------
void drivers_init(void) {}
void keypad_scan_task(uint32_t) {}
char keypad_pop_key(void) {
    if (s_kq_h == s_kq_t) return '\0';
    char c = s_key_q[s_kq_t];
    s_kq_t = (uint8_t)((s_kq_t + 1U) % sizeof(s_key_q));
    return c;
}
static uint32_t s_now_ms = 0;   // current simulated time for key timestamps
char keypad_pop_key_timed(uint32_t* press_ms) {
    char c = keypad_pop_key();
    if (c != '\0' && press_ms != NULL) *press_ms = s_now_ms;
    return c;
}
static void push_key(char c) {
    uint8_t nxt = (uint8_t)((s_kq_h + 1U) % sizeof(s_key_q));
    if (nxt != s_kq_t) { s_key_q[s_kq_h] = c; s_kq_h = nxt; }
}
void door_relay_set(bool unlocked) {
    if (s_relay != unlocked) {
        s_relay = unlocked;
        s_ui_dirty = true;
    }
}
bool door_relay_is_open(void) { return s_relay; }
void buzzer_beep(uint16_t dur, uint32_t) {
    if (!s_quiet) printf("  [BUZZER] %u ms beep\n", (unsigned)dur);
}
void actuator_update_task(uint32_t) {}

void lcd_set_lines(const char* line1, const char* line2) {
    if (strncmp(s_lcd1, line1, 16) != 0 || strncmp(s_lcd2, line2, 16) != 0) {
        snprintf(s_lcd1, sizeof(s_lcd1), "%-16.16s", line1);
        snprintf(s_lcd2, sizeof(s_lcd2), "%-16.16s", line2);
        s_ui_dirty = true;
    }
}
void lcd_refresh_task(void) {}

bool eeprom_is_healthy(void) { return s_eep_ok; }
bool eeprom_probe_recovery(void) { return s_eep_ok; }
bool eeprom_load_auth(AuthStorage* out_auth) {
    if (!s_eep_ok) return false;
    *out_auth = s_eep_auth;
    return true;
}
bool eeprom_save_auth(const AuthStorage* auth) {
    if (!s_eep_ok) return false;
    s_eep_auth = *auth;
    return true;
}
bool eeprom_append_audit(AuditEventType evt, uint8_t detail, uint32_t uptime_s) {
    if (!s_eep_ok) return false;
    s_eep_ring[s_eep_head].timestamp_s = uptime_s;
    s_eep_ring[s_eep_head].event_type  = (uint8_t)evt;
    s_eep_ring[s_eep_head].detail      = detail;
    s_eep_head = (uint8_t)((s_eep_head + 1U) % AUDIT_LOG_CAPACITY);
    if (s_eep_count < AUDIT_LOG_CAPACITY) s_eep_count++;
    return true;
}

void uart_poll_task(uint32_t) {}
void uart_send_auth_telemetry(const uint16_t* dt_ms, uint8_t dt_count,
                              uint8_t pin_len, uint8_t fails, uint8_t tier) {
    if (s_quiet) return;
    printf("  [UART TX -> AI AGENT] {\"type\":\"AUTH_REQ\",\"len\":%u,\"fails\":%u,\"tier\":%u,\"dt\":[",
           pin_len, fails, tier);
    for (uint8_t i = 0; i < dt_count; i++) {
        printf("%s%u", (i > 0) ? "," : "", dt_ms[i]);
    }
    printf("]}\n");
    printf("  >>> 1.5 sn icinde 'Y' (ALLOW), 'O' (OTP=4829) veya 'L' (AI LOCKOUT) bas! (Basmazsan PIN tek basina acar)\n");
}
void uart_send_event_notice(const char* evt, int32_t val) {
    if (!s_quiet) printf("  [UART TX EVENT] %s = %ld\n", evt, (long)val);
}
void uart_send_heartbeat(const char*, uint8_t) {}
bool uart_pop_agent_decision(AgentDecision* out) {
    if (s_agent_cmd.type == AGENT_CMD_NONE) return false;
    *out = s_agent_cmd;
    s_agent_cmd.type = AGENT_CMD_NONE;
    return true;
}
void uart_clear_pending_decision(void) { s_agent_cmd.type = AGENT_CMD_NONE; }
bool uart_agent_online(uint32_t) { return s_agent_on; }

void safety_exit_init(void) {}
bool safety_was_wdt_reset(void) { return false; }
void safety_wdt_arm_for_hang(void) {}
bool safety_exit_requested(void) {
    bool r = s_exit_req;
    s_exit_req = false;
    return r;
}

static const char* evt_name(uint8_t e) {
    switch (e) {
        case EVT_SYSTEM_BOOT:        return "BOOT";
        case EVT_ACCESS_GRANTED:     return "GRANT";
        case EVT_PIN_WRONG:          return "PIN_WRONG";
        case EVT_LOCKOUT_START:      return "LOCK_ON";
        case EVT_LOCKOUT_END:        return "LOCK_OFF";
        case EVT_OTP_CHALLENGE:      return "OTP_REQ";
        case EVT_OTP_GRANTED:        return "OTP_OK";
        case EVT_OTP_FAILED:         return "OTP_FAIL";
        case EVT_AGENT_OFFLINE:      return "AI_OFFLINE";
        case EVT_AGENT_FORCE_LOCK:   return "AI_FORCE_LOCK";
        case EVT_HW_FAULT_I2C:       return "HW_FAULT";
        case EVT_HW_RECOVERED:       return "HW_RECOVERED";
        case EVT_EMERGENCY_EXIT:     return "EMERGENCY_EXIT";
        case EVT_AGENT_ONLINE:       return "AI_ONLINE";
        case EVT_WDT_RESET:          return "WDT_RESET";
        default:                     return "OTHER";
    }
}

static void print_audit_dump(void) {
    printf("\n=== EEPROM RING BUFFER DUMP (%u / %u records) ===\n", s_eep_count, AUDIT_LOG_CAPACITY);
    uint8_t idx = (s_eep_count < AUDIT_LOG_CAPACITY) ? 0U : s_eep_head;
    for (uint8_t i = 0; i < s_eep_count; i++) {
        const AuditRecord* r = &s_eep_ring[idx];
        printf("  #%02u | t=%4lus | %-15s | detail=%u\n",
               i + 1U, (unsigned long)r->timestamp_s, evt_name(r->event_type), r->detail);
        idx = (uint8_t)((idx + 1U) % AUDIT_LOG_CAPACITY);
    }
    printf("=================================================\n");
}

static void factory_reset_eeprom(void) {
    memset(&s_eep_auth, 0, sizeof(s_eep_auth));
    security_hash_pin(DEFAULT_FACTORY_PIN, 4, SYSTEM_HASH_SALT, s_eep_auth.pin_hash);
    s_eep_head = 0;
    s_eep_count = 0;
    s_eep_ok = true;
}

// ============================================================================
// Scripted self-test (simulated clock, 20 ms FSM ticks)
// ============================================================================
static uint32_t s_clock = 0;
static int      s_fails = 0;
static int      s_checks = 0;

static void tick_for(uint32_t ms) {
    uint32_t end = s_clock + ms;
    while (s_clock < end) {
        s_clock += TASK_FSM_PERIOD_MS;
        s_now_ms = s_clock;
        fsm_update_task(s_clock);
    }
}
static void type_keys(const char* keys) {
    for (const char* p = keys; *p; p++) {
        push_key(*p);
        tick_for(200);  // ~200 ms between keystrokes
    }
}
static void check(bool cond, const char* what) {
    s_checks++;
    printf("  [%s] %s\n", cond ? "PASS" : "FAIL", what);
    if (!cond) s_fails++;
}
static bool in_state(FsmState st) { return fsm_get_state() == st; }
static void power_cycle(void) {
    fsm_init(s_clock);
    tick_for(TASK_FSM_PERIOD_MS);
}
static bool digest_is(const char* text, const char* hex) {
    uint8_t out[32];
    security_sha256((const uint8_t*)text, (uint8_t)strlen(text), out);
    char got[65];
    for (int i = 0; i < 32; i++) sprintf(&got[i * 2], "%02x", out[i]);
    return strcmp(got, hex) == 0;
}

static int run_selftest(void) {
    s_quiet = true;
    printf("=== Project 8 FSM self-test ===\n");

    // --- SHA-256 known-answer vectors (FIPS 180-4) ---
    check(digest_is("", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"),
          "SHA-256(\"\") matches the standard test vector");
    check(digest_is("abc", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"),
          "SHA-256(\"abc\") matches the standard test vector");
    check(digest_is("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
                    "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"),
          "SHA-256 two-block (448-bit) message matches the standard test vector");

    // --- Lockout law ---
    check(fsm_compute_lockout_sec(1) == 30,  "T_lock(1) = 30 s");
    check(fsm_compute_lockout_sec(2) == 60,  "T_lock(2) = 60 s");
    check(fsm_compute_lockout_sec(5) == 480, "T_lock(5) = 480 s");
    check(fsm_compute_lockout_sec(6) == 900, "T_lock(6) capped at 900 s (was 960)");
    check(fsm_compute_lockout_sec(200) == 900, "T_lock(k) never exceeds 900 s");

    // --- Base project with NO agent ---
    factory_reset_eeprom();
    s_agent_on = false;
    fsm_init(s_clock);
    tick_for(100);
    check(in_state(FSM_IDLE), "Boot -> IDLE");

    type_keys("1234#");
    tick_for(40);
    check(in_state(FSM_UNLOCKED) && s_relay, "Agent OFFLINE: correct PIN grants on its own");
    tick_for(DOOR_UNLOCK_DURATION_MS);
    check(in_state(FSM_IDLE) && !s_relay, "Relay off and back to IDLE after 5 s");

    type_keys("1111#"); tick_for(DENIED_FEEDBACK_MS + 100);
    type_keys("2222#"); tick_for(DENIED_FEEDBACK_MS + 100);
    type_keys("3333#"); tick_for(40);
    check(in_state(FSM_LOCKOUT) && s_eep_auth.lockout_tier == 1, "3 wrong PINs -> LOCKOUT tier 1");
    type_keys("1234#");
    check(in_state(FSM_LOCKOUT) && !s_relay, "Keys ignored during LOCKOUT");

    power_cycle();
    check(in_state(FSM_LOCKOUT), "RESET during lockout comes back locked");
    tick_for(30000);
    check(in_state(FSM_IDLE), "Lockout ends after 30 s");

    // --- Agent ONLINE, silent -> still grants ---
    s_agent_on = true;
    tick_for(40);
    type_keys("1234#");
    tick_for(40);
    check(in_state(FSM_AGENT_WAIT), "Agent ONLINE: correct PIN waits for agent");
    tick_for(AGENT_DECISION_TIMEOUT_MS + 40);
    check(in_state(FSM_UNLOCKED), "Online agent silent for 1.5 s -> PIN alone grants");
    tick_for(DOOR_UNLOCK_DURATION_MS);

    // --- Agent goes offline mid-wait -> grants ---
    type_keys("1234#"); tick_for(40);
    s_agent_on = false;
    tick_for(40);
    check(in_state(FSM_UNLOCKED), "Agent drops offline during wait -> PIN alone grants");
    tick_for(DOOR_UNLOCK_DURATION_MS);
    s_agent_on = true;
    tick_for(40);

    // --- ALLOW ---
    type_keys("1234#"); tick_for(40);
    s_agent_cmd.type = AGENT_CMD_ALLOW;
    tick_for(40);
    check(in_state(FSM_UNLOCKED), "Agent ALLOW -> UNLOCKED");
    tick_for(DOOR_UNLOCK_DURATION_MS);

    // --- OTP: wrong once = one failed attempt, not a lockout ---
    type_keys("1234#"); tick_for(40);
    s_agent_cmd.type = AGENT_CMD_OTP;
    strcpy(s_agent_cmd.otp_code, "4829");
    tick_for(40);
    check(in_state(FSM_OTP_ENTRY), "Agent OTP -> OTP_ENTRY");
    type_keys("1111#"); tick_for(40);
    check(in_state(FSM_DENIED) && s_eep_auth.fail_count == 1,
          "Wrong OTP -> DENIED, counts as 1 failure (no instant lockout)");
    tick_for(DENIED_FEEDBACK_MS + 100);

    // --- OTP: correct ---
    type_keys("1234#"); tick_for(40);
    s_agent_cmd.type = AGENT_CMD_OTP;
    strcpy(s_agent_cmd.otp_code, "4829");
    tick_for(40);
    type_keys("4829#"); tick_for(40);
    check(in_state(FSM_UNLOCKED) && s_eep_auth.fail_count == 0, "Correct OTP -> UNLOCKED, fails reset");
    tick_for(DOOR_UNLOCK_DURATION_MS);

    // --- Agent LOCKOUT with a SHORTER request than the formula ---
    type_keys("1234#"); tick_for(40);
    s_agent_cmd.type = AGENT_CMD_LOCKOUT;
    s_agent_cmd.lockout_sec = 5;
    tick_for(40);
    check(in_state(FSM_LOCKOUT), "Agent LOCKOUT -> LOCKOUT");
    tick_for(20000);
    check(in_state(FSM_LOCKOUT), "Agent's 5 s request cannot shorten the 30 s lockout");
    tick_for(11000);
    check(in_state(FSM_IDLE), "Lockout ends after max(formula, request) = 30 s");

    // --- Emergency exit from LOCKOUT does not cancel it ---
    s_agent_on = false;
    tick_for(40);
    type_keys("1111#"); tick_for(DENIED_FEEDBACK_MS + 100);
    type_keys("2222#"); tick_for(DENIED_FEEDBACK_MS + 100);
    type_keys("3333#"); tick_for(40);
    check(in_state(FSM_LOCKOUT), "Back in LOCKOUT");
    s_exit_req = true;
    tick_for(40);
    check(in_state(FSM_EMERGENCY) && s_relay, "Exit button -> EMERGENCY, relay ON (fail-safe egress)");
    tick_for(EMERGENCY_HOLD_MS + 40);
    check(in_state(FSM_LOCKOUT) && !s_relay, "After egress window the lockout resumes, relay OFF");

    // --- EEPROM fault ---
    s_eep_ok = false;
    tick_for(40);
    check(in_state(FSM_SAFE_FAULT) && !s_relay, "EEPROM fault -> SAFE_FAULT, relay OFF");
    s_eep_ok = true;
    tick_for(1100);
    check(!in_state(FSM_SAFE_FAULT), "EEPROM recovers -> leaves SAFE_FAULT");

    printf("=== %d checks, %d failed ===\n", s_checks, s_fails);
    return (s_fails == 0) ? 0 : 1;
}

int main(int argc, char** argv) {
    factory_reset_eeprom();

    if (argc > 1 && strcmp(argv[1], "--selftest") == 0) {
        return run_selftest();
    }

    uint64_t t0 = GetTickCount64();
    printf("==============================================================\n");
    printf(" CMPE 420 Project 8 - Canli PC FSM Simulatoru (Fabrika PIN: 1234)\n");
    printf("==============================================================\n");
    printf(" Klavye Kontrolleri:\n");
    printf("   0-9, *, #  -> Keypad tuslari (Enter'a basmana gerek yok!)\n");
    printf("   A          -> AI ajan baglantisi ac/kapat (heartbeat ACK)\n");
    printf("   Y          -> AI ajan karari: ALLOW (itiraz yok)\n");
    printf("   O          -> AI ajan karari: OTP Challenge (Kod: 4829)\n");
    printf("   L          -> AI ajan karari: 15 sn LOCKOUT istegi\n");
    printf("   E          -> Acil cikis butonu (INT0)\n");
    printf("   F          -> I2C/EEPROM kablo kopma hatasi ac/kapat (Fault Injection)\n");
    printf("   R          -> MCU Reset / Guc kesintisi simule et (Anti-Reset testi)\n");
    printf("   D          -> 20 kayitlik EEPROM Audit Log dokumu (DUMP)\n");
    printf("   Q          -> Cikis\n");
    printf("==============================================================\n");

    fsm_init(0);

    while (1) {
        uint32_t now_ms = (uint32_t)(GetTickCount64() - t0);

        while (_kbhit()) {
            int ch = _getch();
            if (ch == 'q' || ch == 'Q') {
                printf("\nSimulator kapatildi.\n");
                return 0;
            } else if ((ch >= '0' && ch <= '9') || ch == '*' || ch == '#') {
                push_key((char)ch);
            } else if (ch == 'a' || ch == 'A') {
                s_agent_on = !s_agent_on;
                printf("  [AI AGENT] Baglanti: %s\n", s_agent_on ? "ONLINE" : "OFFLINE");
                s_ui_dirty = true;
            } else if (ch == 'y' || ch == 'Y') {
                printf("  [UART RX <- AI AGENT] {\"cmd\":\"ALLOW\"}\n");
                s_agent_cmd.type = AGENT_CMD_ALLOW;
            } else if (ch == 'o' || ch == 'O') {
                printf("  [UART RX <- AI AGENT] {\"cmd\":\"OTP\",\"code\":\"4829\"} -> Simdi 4829# gir!\n");
                s_agent_cmd.type = AGENT_CMD_OTP;
                strcpy(s_agent_cmd.otp_code, "4829");
            } else if (ch == 'l' || ch == 'L') {
                printf("  [UART RX <- AI AGENT] {\"cmd\":\"LOCKOUT\",\"sec\":15}\n");
                s_agent_cmd.type = AGENT_CMD_LOCKOUT;
                s_agent_cmd.lockout_sec = 15;
            } else if (ch == 'e' || ch == 'E') {
                printf("  [INT0] Acil cikis butonuna basildi!\n");
                s_exit_req = true;
            } else if (ch == 'f' || ch == 'F') {
                s_eep_ok = !s_eep_ok;
                printf("  [FAULT INJECTION] I2C EEPROM baglantisi: %s\n", s_eep_ok ? "DUZELDI" : "KOPTU!");
                s_ui_dirty = true;
            } else if (ch == 'r' || ch == 'R') {
                printf("  [POWER CYCLE] MCU Resetlendi! (EEPROM korunuyor)\n");
                t0 = GetTickCount64();
                now_ms = 0;
                fsm_init(0);
                s_ui_dirty = true;
            } else if (ch == 'd' || ch == 'D') {
                print_audit_dump();
            }
        }

        s_now_ms = now_ms;
        fsm_update_task(now_ms);
        render_dashboard(now_ms);
        Sleep(20); // 50 Hz (20 ms) FSM period
    }
}
