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
#define USE_MOCK_DRIVERS          1

// ---- ATmega328P Pin Mapping (Arduino Uno Digital / Analog Numbering) -------
// UART: PD0 (RX / D0), PD1 (TX / D1) -> Connected to COMPIM + Virtual Terminal
// I2C : PC4 (SDA / A4), PC5 (SCL / A5) -> Connected to 24C04 External EEPROM

// 4x4 Matrix Keypad
#define PIN_KP_ROW0               4   // PD4
#define PIN_KP_ROW1               5   // PD5
#define PIN_KP_ROW2               6   // PD6
#define PIN_KP_ROW3               7   // PD7
#define PIN_KP_COL0               8   // PB0 (INPUT_PULLUP)
#define PIN_KP_COL1               9   // PB1 (INPUT_PULLUP)
#define PIN_KP_COL2               10  // PB2 (INPUT_PULLUP)
#define PIN_KP_COL3               11  // PB3 (INPUT_PULLUP)

// Actuators
#define PIN_DOOR_RELAY            12  // PB4 (Active HIGH -> Transistor + Relay)
#define PIN_BUZZER                13  // PB5 (Active HIGH -> Piezo Buzzer)

// LM016L 16x2 Character LCD (4-bit mode)
#define PIN_LCD_RS                2   // PD2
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
#define TASK_HEALTH_PERIOD_MS     500UL

// ---- Security & Timing Constants (Student 2: FSM Parameters) ---------------
#define MIN_PIN_LEN               4U
#define MAX_PIN_LEN               6U
#define OTP_LEN                   4U
#define MAX_FAILED_ATTEMPTS       3U
#define BASE_LOCKOUT_SEC          30UL    // T0 = 30s -> 30 * 2^(tier-1)
#define MAX_LOCKOUT_TIER          6U      // Caps at 30 * 2^5 = 960s

#define PIN_INPUT_TIMEOUT_MS      10000UL // 10s inactivity clears PIN buffer
#define AGENT_WAIT_TIMEOUT_MS     2500UL  // 2.5s Fail-Closed supervisory wait
#define OTP_INPUT_TIMEOUT_MS      20000UL // 20s window to enter 4-digit OTP
#define DOOR_UNLOCK_DURATION_MS   5000UL  // 5s door strike energizing window
#define DENIED_FEEDBACK_MS        1800UL  // 1.8s denial status display

// Default Factory PIN ("1234") initialized on first EEPROM format
#define DEFAULT_FACTORY_PIN       "1234"
#define SYSTEM_HASH_SALT          0x434D5045UL // "CMPE" 32-bit static salt

// EEPROM Audit Ring Buffer Capacity
#define AUDIT_LOG_CAPACITY        20U

#endif // CONFIG_H
