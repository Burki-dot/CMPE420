#ifndef SAFETY_H
#define SAFETY_H

#include <stdbool.h>
#include <stdint.h>
#include "interfaces.h"

// ============================================================================
// Student 4 (Ata): Hardware Watchdog (1 s) & Emergency Exit (INT0) Module
// ============================================================================

// Must be called at the very start of setup() (before drivers_init()) so that:
//   1. MCUSR is read before any library clears it, preserving WDRF.
//   2. WDRF is cleared and wdt_disable() is called to prevent a boot reset loop.
void safety_boot_capture(void);

// Returns true if the MCU booted due to a hardware Watchdog reset (WDRF=1).
bool safety_was_wdt_reset(void);

// Returns the raw MCUSR byte captured during safety_boot_capture().
uint8_t safety_get_boot_mcusr(void);

#endif // SAFETY_H
