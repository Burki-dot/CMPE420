#include <Arduino.h>
#include <avr/wdt.h>
#include "config.h"
#include "safety.h"

// ============================================================================
// Student 4 (Ata): Supervisory Watchdog (1 s) & Fail-Safe Egress (INT0)
// ============================================================================

static volatile bool g_exit_requested = false;
static uint8_t       g_boot_mcusr = 0U;
static bool          g_wdt_reset_at_boot = false;

static void exit_button_isr(void) {
    g_exit_requested = true; // Keep ISR minimal; FSM handles transition & logging
}

void safety_boot_capture(void) {
    // Capture reset flags before clearing WDRF, then disable WDT during init
    cli();
    g_boot_mcusr = MCUSR;
    g_wdt_reset_at_boot = ((g_boot_mcusr & (1U << WDRF)) != 0U);
    MCUSR &= ~(1U << WDRF);
#if PROTEUS_WDT_DEMO
    // Demo hex: after a cold boot the watchdog is already off, so skip
    // wdt_disable(); in Proteus any watchdog instruction can block the later
    // HANG arm. After a watchdog reset it is still running (16 ms), so stop it.
    if (g_wdt_reset_at_boot) {
        wdt_disable();
    }
#else
    wdt_disable();
#endif
    sei();
}

bool safety_was_wdt_reset(void) {
    return g_wdt_reset_at_boot;
}

uint8_t safety_get_boot_mcusr(void) {
    return g_boot_mcusr;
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
    // Report WDT reset over UART once Serial is initialized by drivers_init()
    if (g_wdt_reset_at_boot) {
        Serial.println(F("{\"type\":\"EVENT\",\"evt\":\"WDT_RESET\",\"val\":1}"));
    }

#if PROTEUS_WDT_DEMO
    // Proteus demo hex: leave the watchdog off. Any kick would switch it off
    // for good in Proteus, so it is armed only by the HANG test (see config.h).
#else
    cli();
    wdt_reset();
    MCUSR &= ~(1U << WDRF);
    wdt_enable(WDTO_1S); // 1 s supervisory watchdog per spec & Test T11
    sei();
#endif
}

void safety_wdt_kick(void) {
#if !PROTEUS_WDT_DEMO
    wdt_reset();
#endif
}

void safety_wdt_arm_for_hang(void) {
#if PROTEUS_WDT_DEMO
    // First watchdog instruction since a cold boot, so Proteus honours it.
    // Interrupts off so the two-write timed sequence cannot be split.
    cli();
    wdt_enable(WDTO_1S);
    sei();
#endif
    // Real build: the watchdog is already armed and kicked by the loop, so
    // nothing to do; the HANG loop simply stops kicking it.
}
