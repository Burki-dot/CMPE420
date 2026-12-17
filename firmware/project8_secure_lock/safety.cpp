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
    wdt_disable();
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

    cli();
    wdt_reset();
    MCUSR &= ~(1U << WDRF);
    wdt_enable(WDTO_1S); // 1 s supervisory watchdog per spec & Test T11
    sei();
}

void safety_wdt_kick(void) {
    wdt_reset();
}
