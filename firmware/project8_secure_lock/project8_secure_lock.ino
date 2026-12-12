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
static uint32_t g_last_keypad_ms   = 0UL;
static uint32_t g_last_uart_ms     = 0UL;
static uint32_t g_last_actuator_ms = 0UL;
static uint32_t g_last_fsm_ms      = 0UL;
static uint32_t g_last_lcd_ms      = 0UL;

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

    uint32_t now_ms = millis();
    g_last_keypad_ms   = now_ms;
    g_last_uart_ms     = now_ms;
    g_last_actuator_ms = now_ms;
    g_last_fsm_ms      = now_ms;
    g_last_lcd_ms      = now_ms;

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

    // Supervisory Hardware Watchdog heartbeat
    safety_wdt_kick();
}
