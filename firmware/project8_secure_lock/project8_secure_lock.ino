// ============================================================================
// CMPE 420 / CMSE 423 - Project 8: Secure Keypad Access Lock & Context Sentry
// Student 2 Deliverable: Non-Blocking Multi-Rate Time-Triggered Superloop
// Target MCU: ATmega328P (Arduino Uno) inside Proteus VSM
// Policy: ZERO blocking delay() calls anywhere in firmware.
// ============================================================================

#include <Arduino.h>
#include <avr/wdt.h>
#include "config.h"
#include "interfaces.h"
#include "fsm.h"

// Periodic task timestamps (unsigned 32-bit wraparound-safe)
static uint32_t g_last_keypad_ms    = 0UL;
static uint32_t g_last_uart_ms      = 0UL;
static uint32_t g_last_actuator_ms  = 0UL;
static uint32_t g_last_fsm_ms       = 0UL;
static uint32_t g_last_lcd_ms       = 0UL;
static uint32_t g_last_heartbeat_ms = 0UL;

// ---- Student 4 (Ata) placeholders: watchdog + emergency exit ---------------
// These live here until safety.cpp exists; Ata can move them there unchanged.
static volatile bool g_exit_requested = false;

static void exit_button_isr(void) {
    g_exit_requested = true;   // Keep the ISR tiny: the FSM does the work
}

void safety_exit_init(void) {
    pinMode(PIN_EXIT_BUTTON, INPUT_PULLUP);
    attachInterrupt(digitalPinToInterrupt(PIN_EXIT_BUTTON), exit_button_isr, FALLING);
}

bool safety_exit_requested(void) {
    noInterrupts();
    bool req = g_exit_requested;
    g_exit_requested = false;
    interrupts();
    return req;
}

void safety_wdt_init(void) {
    // Clear WDRF in MCUSR first to prevent continuous reset loops on AVR
    cli();
    wdt_reset();
    MCUSR &= ~(1U << WDRF);
    wdt_enable(WDTO_2S);
    sei();
}

void safety_wdt_kick(void) {
    wdt_reset();
}

void setup(void) {
    drivers_init();
    safety_exit_init();

    uint32_t now_ms = millis();
    g_last_keypad_ms    = now_ms;
    g_last_uart_ms      = now_ms;
    g_last_actuator_ms  = now_ms;
    g_last_fsm_ms       = now_ms;
    g_last_lcd_ms       = now_ms;
    g_last_heartbeat_ms = now_ms;

    fsm_init(now_ms);
    safety_wdt_init();
}

void loop(void) {
    uint32_t now_ms = millis();

    // Task 1 (200 Hz / 5 ms): Matrix keypad scan & state-machine debouncer
    if ((now_ms - g_last_keypad_ms) >= TASK_KEYPAD_PERIOD_MS) {
        g_last_keypad_ms = now_ms;
        keypad_scan_task(now_ms);
    }

    // Task 2 (100 Hz / 10 ms): Full-duplex UART JSON parser & non-blocking DUMP
    if ((now_ms - g_last_uart_ms) >= TASK_UART_PERIOD_MS) {
        g_last_uart_ms = now_ms;
        uart_poll_task(now_ms);
    }

    // Task 3 (100 Hz / 10 ms): Non-blocking buzzer pulse cutoff & relay guard
    if ((now_ms - g_last_actuator_ms) >= TASK_ACTUATOR_PERIOD_MS) {
        g_last_actuator_ms = now_ms;
        actuator_update_task(now_ms);
    }

    // Task 4 (50 Hz / 20 ms): Core Timed Extended FSM transition engine
    if ((now_ms - g_last_fsm_ms) >= TASK_FSM_PERIOD_MS) {
        g_last_fsm_ms = now_ms;
        fsm_update_task(now_ms);
    }

    // Task 5 (5 Hz / 200 ms): Dirty-flagged Character LCD screen refresh
    if ((now_ms - g_last_lcd_ms) >= TASK_LCD_PERIOD_MS) {
        g_last_lcd_ms = now_ms;
        lcd_refresh_task();
    }

    // Task 6 (1 Hz / 1 s): Heartbeat to the AI agent; its ACK reply keeps
    // the agent marked online (no reply for 3 s -> base rules only)
    if ((now_ms - g_last_heartbeat_ms) >= TASK_HEARTBEAT_PERIOD_MS) {
        g_last_heartbeat_ms = now_ms;
        uart_send_heartbeat(fsm_get_state_name(fsm_get_state()), fsm_get_lockout_tier());
    }

    // Supervisory Hardware Watchdog heartbeat
    safety_wdt_kick();
}
