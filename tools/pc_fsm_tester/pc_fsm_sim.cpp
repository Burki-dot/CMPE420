// ============================================================================
// Interactive Windows Console Simulator for Student 2's Real TEFSM Code
// Links directly against ../../firmware/project8_secure_lock/fsm.cpp & security_hash.cpp
// Kept outside the Arduino sketch folder so Arduino IDE builds cleanly.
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

static char         s_key_q[16];
static uint8_t      s_kq_h = 0, s_kq_t = 0;
static AgentDecision s_agent_cmd = {AGENT_CMD_NONE, "", 0};

static void render_dashboard(uint32_t now_ms) {
    if (!s_ui_dirty) return;
    s_ui_dirty = false;
    printf("\n+------------------------------------------------------+\n");
    printf("| [t=%6.1fs] FSM=%-12s | RELAY=%-6s | I2C=%-4s |\n",
           now_ms / 1000.0,
           fsm_get_state_name(fsm_get_state()),
           s_relay ? "OPEN!" : "LOCKED",
           s_eep_ok ? "OK" : "FAIL");
    printf("| LCD Line 1: [%-16s]                       |\n", s_lcd1);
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
void door_relay_set(bool unlocked) {
    if (s_relay != unlocked) {
        s_relay = unlocked;
        s_ui_dirty = true;
    }
}
bool door_relay_is_open(void) { return s_relay; }
void buzzer_beep(uint16_t dur, uint32_t) {
    printf("  [BUZZER] %u ms beep\n", (unsigned)dur);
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
    printf("  [UART TX -> AI AGENT] {\"type\":\"AUTH_REQ\",\"len\":%u,\"fails\":%u,\"tier\":%u,\"dt\":[",
           pin_len, fails, tier);
    for (uint8_t i = 0; i < dt_count; i++) {
        printf("%s%u", (i > 0) ? "," : "", dt_ms[i]);
    }
    printf("]}\n");
    printf("  >>> Simdi 2.5 sn icinde 'G' (GRANT), 'O' (OTP=4829) veya 'L' (AI LOCKOUT) tusuna bas! (Basmazsan Fail-Closed reddeder)\n");
}
void uart_send_event_notice(const char* evt, int32_t val) {
    printf("  [UART TX EVENT] %s = %ld\n", evt, (long)val);
}
bool uart_pop_agent_decision(AgentDecision* out) {
    if (s_agent_cmd.type == AGENT_CMD_NONE) return false;
    *out = s_agent_cmd;
    s_agent_cmd.type = AGENT_CMD_NONE;
    return true;
}
void uart_clear_pending_decision(void) { s_agent_cmd.type = AGENT_CMD_NONE; }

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
        case EVT_AGENT_TIMEOUT_DENY: return "AI_TIMEOUT_DENY";
        case EVT_AGENT_FORCE_LOCK:   return "AI_FORCE_LOCK";
        case EVT_HW_RECOVERED:       return "HW_RECOVERED";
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

int main(void) {
    s_eep_auth.pin_hash       = security_hash_pin(DEFAULT_FACTORY_PIN, 4, SYSTEM_HASH_SALT);
    s_eep_auth.fail_count     = 0;
    s_eep_auth.lockout_tier   = 0;
    s_eep_auth.lockout_active = 0;

    uint64_t t0 = GetTickCount64();
    printf("==============================================================\n");
    printf(" CMPE 420 Project 8 - Canli PC FSM Simulatoru (Fabrika PIN: 1234)\n");
    printf("==============================================================\n");
    printf(" Klavye Kontrolleri:\n");
    printf("   0-9, *, #  -> Keypad tuslari (Enter'a basmana gerek yok!)\n");
    printf("   G          -> Python AI Ajan yaniti: GRANT (Kapiyi ac)\n");
    printf("   O          -> Python AI Ajan yaniti: OTP Challenge (Kod: 4829)\n");
    printf("   L          -> Python AI Ajan yaniti: 15 sn Zorunlu LOCKOUT\n");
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
                uint8_t nxt = (uint8_t)((s_kq_h + 1U) % sizeof(s_key_q));
                if (nxt != s_kq_t) { s_key_q[s_kq_h] = (char)ch; s_kq_h = nxt; }
            } else if (ch == 'g' || ch == 'G') {
                printf("  [UART RX <- AI AGENT] {\"cmd\":\"GRANT\"}\n");
                s_agent_cmd.type = AGENT_CMD_GRANT;
            } else if (ch == 'o' || ch == 'O') {
                printf("  [UART RX <- AI AGENT] {\"cmd\":\"OTP\",\"code\":\"4829\"} -> Simdi 4829# gir!\n");
                s_agent_cmd.type = AGENT_CMD_OTP;
                strcpy(s_agent_cmd.otp_code, "4829");
            } else if (ch == 'l' || ch == 'L') {
                printf("  [UART RX <- AI AGENT] {\"cmd\":\"LOCKOUT\",\"sec\":15}\n");
                s_agent_cmd.type = AGENT_CMD_LOCKOUT;
                s_agent_cmd.lockout_sec = 15;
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

        fsm_update_task(now_ms);
        render_dashboard(now_ms);
        Sleep(20); // 50 Hz (20 ms) FSM period
    }
}
