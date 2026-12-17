#ifndef CONFIG_H
#define CONFIG_H

#include <stdint.h>

// ============================================================================
// CMPE 420 / CMSE 423 - Project 8: Secure Keypad Access Lock & Context Sentry
// Shared System Configuration & Pinout Contract (ATmega328P / Arduino Uno)
// ============================================================================

// Set to 1 so Student 2 can compile and test FSM standalone via Serial/Proteus
// Virtual Terminal before Student 3 finishes physical keypad/LCD/I2C drivers.
// Set to 0 when linking Student 3's hardware driver implementation.
#ifndef USE_MOCK_DRIVERS          // PC driver tests pass -DUSE_MOCK_DRIVERS=0
#define USE_MOCK_DRIVERS          0
#endif

// ---- ATmega328P Pin Mapping (Arduino Uno Digital / Analog Numbering) -------
// All 20 Uno pins are used. Student 1 (Ilay) wires the Proteus schematic to
// exactly this table; see README.md section 2.
//
// UART: PD0 (RX / D0), PD1 (TX / D1) -> Connected to COMPIM + Virtual Terminal
// I2C : PC4 (SDA / A4), PC5 (SCL / A5) -> Connected to 24C04 External EEPROM

// Emergency exit / request-to-exit pushbutton (to GND, internal pull-up)
#define PIN_EXIT_BUTTON           2   // PD2 = INT0 (falling-edge interrupt)

// 4x3 Matrix Keypad (Proteus KEYPAD-PHONE: digits, '*' and '#')
#define KEYPAD_ROWS               4U
#define KEYPAD_COLS               3U
#define PIN_KP_ROW0               4   // PD4
#define PIN_KP_ROW1               5   // PD5
#define PIN_KP_ROW2               6   // PD6
#define PIN_KP_ROW3               7   // PD7
#define PIN_KP_COL0               8   // PB0 (INPUT_PULLUP)
#define PIN_KP_COL1               9   // PB1 (INPUT_PULLUP)
#define PIN_KP_COL2               10  // PB2 (INPUT_PULLUP)

// Actuators
#define PIN_DOOR_RELAY            12  // PB4 (Active HIGH -> Transistor + Relay)
#define PIN_BUZZER                13  // PB5 (Active HIGH -> Piezo Buzzer)

// LM016L 16x2 Character LCD (4-bit mode, RW tied to GND)
#define PIN_LCD_RS                11  // PB3
#define PIN_LCD_EN                3   // PD3
#define PIN_LCD_D4                A0  // PC0
#define PIN_LCD_D5                A1  // PC1
#define PIN_LCD_D6                A2  // PC2
#define PIN_LCD_D7                A3  // PC3

// ---- Non-Blocking Cooperative Scheduler Periods (ms) -----------------------
#define TASK_KEYPAD_PERIOD_MS     5UL
#define TASK_UART_PERIOD_MS       10UL
#define TASK_ACTUATOR_PERIOD_MS   10UL
#define TASK_FSM_PERIOD_MS        20UL
#define TASK_LCD_PERIOD_MS        200UL
#define TASK_HEARTBEAT_PERIOD_MS  1000UL  // {"type":"HB",...} to the AI agent

// ---- Security & Timing Constants (Student 2: FSM Parameters) ---------------
#define MIN_PIN_LEN               4U
#define MAX_PIN_LEN               6U
#define OTP_LEN                   4U
#define MAX_FAILED_ATTEMPTS       3U
#define BASE_LOCKOUT_SEC          30UL    // T_lock(k) = min(30 * 2^(k-1), 900)
#define MAX_LOCKOUT_SEC           900UL   // Hard cap on any lockout duration
#define MAX_LOCKOUT_TIER          6U      // Tier counter saturates here (>= 900s)

#define PIN_INPUT_TIMEOUT_MS      10000UL // 10s inactivity clears PIN buffer
#define OTP_INPUT_TIMEOUT_MS      20000UL // 20s window to enter 4-digit OTP
#define DOOR_UNLOCK_DURATION_MS   5000UL  // 5s door strike energizing window
#define DENIED_FEEDBACK_MS        1800UL  // 1.8s denial status display
#define EMERGENCY_HOLD_MS         10000UL // Door held open 10s after exit press

// ---- AI Agent Link (bonus) - the agent is OPTIONAL --------------------------
// The agent counts as online while it has sent any line within this window
// (it answers every 1s heartbeat with {"cmd":"ACK"}).
#define AGENT_OFFLINE_TIMEOUT_MS  3000UL
// After a correct PIN, how long an ONLINE agent gets to object (OTP / LOCKOUT).
// If it stays silent, the lock grants on the correct PIN alone (base rules).
#define AGENT_DECISION_TIMEOUT_MS 1500UL

// ---- PIN Hashing (salted SHA-256, truncated) --------------------------------
#define PIN_HASH_LEN              16U     // Stored bytes of the SHA-256 digest
#define DEFAULT_FACTORY_PIN       "1234"  // Initialized on first EEPROM format
#define SYSTEM_HASH_SALT          0x434D5045UL // "CMPE" 32-bit salt

// EEPROM Audit Ring Buffer Capacity
#define AUDIT_LOG_CAPACITY        20U

// ---- Proteus watchdog demo (test T11) ---------------------------------------
// Proteus 8 has a known AVR bug: after wdt_enable(), ANY further watchdog
// instruction (WDR / wdt_reset() / a second wdt_enable()) switches the
// watchdog off for good. So in Proteus the 1 s watchdog dies on the loop's
// first kick and the HANG test can never reset the board.
// 1 = Proteus demo hex: the watchdog is NOT armed at boot and NOT kicked;
//     the HANG debug command arms it once (1 s) and freezes, so the reset,
//     MCUSR.WDRF and the WDT_RESET audit record can be shown in Proteus.
// 0 = real ATmega328P: armed at boot, kicked every loop pass (supervises).
#ifndef PROTEUS_WDT_DEMO
#define PROTEUS_WDT_DEMO          1
#endif

#endif // CONFIG_H
