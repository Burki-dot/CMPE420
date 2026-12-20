# Technical Report Sections — Student 1 (Ilay: Hardware & Simulation Architect)

Ready to paste into `report.pdf` as Sections 2 and 3. Every value below was taken from the saved Proteus project (`proteus/project8_secure_lock.pdsprj`), `firmware/project8_secure_lock/config.h` and `drivers_hw.cpp`, or the captures in the figure list. Figures are referenced as F1–F9. Their files are listed at the end.

---

## Section 2. System Architecture and Pin Map (~1 page)

### 2.1 Two-layer architecture

The system has two layers joined by one serial link.

- **Layer 1 (real-time, inside Proteus VSM):** an ATmega328P at 16 MHz runs the firmware as a non-blocking cooperative superloop. It scans the keypad, verifies the salted SHA-256 PIN hash, drives the door relay and buzzer, writes the audit log to an external 24C04 I2C EEPROM, updates the LCD, and sends JSON telemetry over UART at 9600 baud, 8N1.
- **Layer 2 (supervisory, on the host PC):** the Python agent `sentry_agent.py` reads that telemetry and replies with `ACK`, `ALLOW`, `OTP` or `LOCKOUT`.
- **The bridge:** a COMPIM component in the schematic connects the MCU's UART to the virtual port pair `CNCA0 ↔ CNCB0` created by com0com. COMPIM opens `CNCA0`, and the agent opens `CNCB0`.

The agent can only make access stricter, and the relay is driven only by the MCU. If the agent stops, the lock keeps working on the base rules.

The schematic is drawn as six labelled blocks, one per function (F1):

| Block | Parts | Purpose |
|---|---|---|
| `MCU + LCD` | U1 `ATMEGA328P`, LCD1 `LM016L` | Controller and the 16x2 user display |
| `INPUTS: KEYPAD` | `KEYPAD-PHONE` (4 rows × 3 columns) | PIN and OTP entry |
| `INPUTS: EXIT + RESET` | `BUTTON` EXIT, `BUTTON` RESET, R5 10 kΩ | Emergency exit request (INT0) and MCU reset |
| `I2C BUS (EEPROM)` | U2 `M24C04`, R1/R2 4.7 kΩ, R6 10 kΩ, `I2C_CUT` (`SW-SPST`) | Audit log and auth storage, plus the fault-injection switch |
| `POWER STAGE: RELAY DRIVER + BUZZER` | Q1 `BC547`, R3 1 kΩ, RL1 5 V `RELAY`, D1 `1N4007`, D2 `LED-GREEN` + R4 330 Ω, BUZ1 `BUZZER` | Door strike and audible feedback |
| `COMMS (UART / COMPIM)` | P1 `COMPIM`, `VIRTUAL TERMINAL`, oscilloscope | Agent link and serial monitoring |

The logic analyser and the I2C debugger sit outside the blocks, at the left of the sheet. They connect to the circuit by net labels (`ROW1`–`ROW4`, `SDA`, `SCL`, `MCU_TX`).

### 2.2 Pin map (frozen in `config.h`)

All 20 I/O pins of the Uno-compatible ATmega328P are used.

| Function | Signal | Uno pin | AVR port | Electrical notes |
|---|---|---|---|---|
| UART to agent | RX / TX | D0 / D1 | PD0 / PD1 | 9600 baud, 8N1. COMPIM drives RX; TX goes to COMPIM and the Virtual Terminal |
| Emergency exit | INT0 | D2 | PD2 | Button to GND, internal pull-up, falling-edge interrupt |
| LCD enable | EN | D3 | PD3 | LCD in 4-bit mode, RW tied to GND |
| Keypad rows | R0–R3 | D4–D7 | PD4–PD7 | Driven low one at a time during the scan, Hi-Z otherwise |
| Keypad columns | C0–C2 | D8–D10 | PB0–PB2 | Inputs with internal pull-ups |
| LCD register select | RS | D11 | PB3 | — |
| Door relay | `RELAY_CMD` | D12 | PB4 | HIGH = door open, through Q1 |
| Buzzer | `BUZZER` | D13 | PB5 | HIGH = on, timed by the firmware without blocking |
| LCD data | D4–D7 | A0–A3 | PC0–PC3 | 4-bit bus |
| I2C | SDA / SCL | A4 / A5 | PC4 / PC5 | 4.7 kΩ pull-ups, 100 kHz |
| Reset | RESET | — | PC6 | R5 10 kΩ pull-up, RESET button to GND |

**Why there are no spare pins for extra parts.** The parallel LCD takes 6 pins, the keypad 7, UART 2, I2C 2, and relay, buzzer and exit button 1 each, which adds up to 20. So the roadmap's reed switch, status LEDs and A2 debug pin were left out. None of them is in the assignment's Project 8 parts list. The parts we use match that list: ATmega328P, keypad, 24C04 I2C EEPROM, 5 V relay, LM016L, buzzer and Virtual Terminal.

**Keypad part.** The assignment says "4x4 KEYPAD-PHONE". Proteus's `KEYPAD-PHONE` part is the telephone layout (0–9, `*`, `#`), which has 4 rows and 3 columns. We use exactly that part, so the firmware scans 4 × 3.

### 2.3 Electrical design decisions

**Relay driver (low-side NPN switch).**
- PB4 drives the base of Q1 (`BC547`) through R3 = 1 kΩ, so I_B ≈ (5 − 0.7) V / 1 kΩ ≈ 4.3 mA.
- That saturates Q1 with a wide margin for a small 5 V relay coil, while keeping the AVR pin current far below its 40 mA absolute maximum.
- The relay coil sits between +5 V and the collector (net `COIL_LOW`).
- The voltmeter reads **+4.41 V** across the energised coil (F4a). The missing ≈ 0.59 V is Q1's collector-emitter saturation voltage, which shows Q1 is fully on.

**Flyback diode.**
- D1 (`1N4007`) sits across the coil, cathode to +5 V.
- When Q1 switches off, the coil's current cannot stop instantly (V = L·di/dt). Without the diode, `COIL_LOW` would spike far above the 5 V rail and stress Q1.
- With D1, the current circulates through the diode and `COIL_LOW` is clamped at about one diode drop above +5 V.

**Door strike stand-in.** The relay's normally-open contact switches D2 (`LED-GREEN`) through R4 = 330 Ω. So "door unlocked" can be seen directly on the schematic (F4b), separately from the MCU-side signal.

**I2C bus.**
- R1 and R2 (4.7 kΩ) pull SDA and SCL up to +5 V on the MCU side.
- The I2C standard allows at most 3 mA sink current, which needs R_min = (5 − 0.4) V / 3 mA ≈ 1.53 kΩ. 4.7 kΩ is safely above that.
- For an assumed bus capacitance of about 50 pF, the rise time is t_r ≈ 0.85 · R · C ≈ 0.2 µs. That is well inside the 1 µs limit of standard mode (100 kHz, the clock the driver uses).
- U2's write-control pin `WC` is tied to GND, so writes are enabled. Its enable pins are strapped so that the chip answers at bus address `0xA0`, which is the address seen in the I2C debugger capture.

**Fault-injection switch `I2C_CUT` on SCL.**
- `I2C_CUT` (`SW-SPST`) is in series with SCL, between the MCU side (net `SCL`) and the EEPROM side (net `SCL_EE`).
- R6 (10 kΩ) holds `SCL_EE` high while the switch is open.
- Opening the switch is the "sensor disconnect" fault the assignment asks to show live. With no clock, the EEPROM never acknowledges its address. The driver sees a NACK, the bus health check fails, and the FSM goes to `SAFE_FAULT` with the relay off and `FAULT: I2C/MEM` on the LCD.
- **Why SCL rather than SDA.** The original plan put the switch on SDA. In Proteus, the SPST switch on the data line would not pass the EEPROM's acknowledge back to the MCU: the I2C debugger showed the ACK bit as undefined ("?"), and the lock booted straight into `SAFE_FAULT` even with the switch closed. So on 16 Dec the switch was moved to the clock line, and R6 was added on the EEPROM side. With it there, the bus works normally when the switch is closed, and opening it still produces the intended fault.
- Cutting the clock also stops every transfer in both directions with one switch. Because R6 holds `SCL_EE` at the idle level, the chip simply waits and resumes when the switch closes. The pull-ups R1/R2 stay on the MCU side, so the MCU's bus lines keep valid levels and the driver can keep polling for recovery.

**EEPROM model.** The first runs used the `24C04A` model, which booted into the EEPROM fault because of corrupt stored data from earlier runs. It was replaced by the pin-compatible `M24C04` model and the simulated EEPROM contents were cleared.

**Reset button.** RESET has R5 (10 kΩ) to +5 V and a push button to GND. It is used for test T4: a reset during a lockout must not cancel the lockout.

**UART wiring.**
- COMPIM names its pins from the circuit's side. Its `RXD` pin delivers the bytes received from the PC, so it goes to the MCU's RX (PD0). Its `TXD` pin takes the MCU's TX (PD1).
- The Virtual Terminal's `RXD` input is wired only to `MCU_TX`, and its `TXD` output is left open. Only COMPIM drives the MCU's RX line, so two outputs never fight on one net.
- So the terminal is a listen-only monitor. Commands such as `DUMP` and `STATUS` are typed in the agent console, which sends them through COMPIM.

**MCU settings.** U1 is set to 16 MHz. With the 1 MHz default, the 9600-baud UART and all firmware timing would be wrong. Its Program File points to `project8_secure_lock.hex` by a relative path, so the project runs from any folder as long as the `.pdsprj` and the `.hex` stay together.

---

## Section 3. Proteus Schematic and Instrument Captures (~1.5 pages)

### 3.1 Virtual instruments

| Instrument | Connected to | What it verifies |
|---|---|---|
| Digital oscilloscope (DC coupling) | A = `RELAY_CMD` (PB4), B = `COIL_LOW` | The relay command from the MCU and the transistor's response; the flyback behaviour at switch-off |
| DC voltmeter | Across the relay coil (+5 V to `COIL_LOW`) | Coil voltage: 0.00 V idle, +4.41 V energised |
| Logic analyser | A0–A3 = `ROW1`–`ROW4`, A4 = `SDA`, A5 = `SCL`, A6 = `MCU_TX` | Keypad scan, I2C traffic and UART frames on one time base |
| I2C debugger | `SDA`, `SCL` (MCU side of `I2C_CUT`) | Decoded EEPROM transactions with ACK/NACK |
| Virtual Terminal (9600 8N1) | RXD ← `MCU_TX` only | JSON heartbeats, events and the `DUMP` output |
| COMPIM (`CNCA0`, 9600 8N1) | `MCU_RX`, `MCU_TX` | Two-way link to the Python agent on `CNCB0` |

### 3.2 Captures and what each one proves

**F1 – Complete schematic.** Shows the six labelled blocks of Section 2.1 and all instruments. Every connection follows the pin map in Section 2.2.

**F2 – Relay command and coil (oscilloscope).**
- F2a shows the switch-on edge: when the door is unlocked, `RELAY_CMD` (A, yellow) goes high and `COIL_LOW` (B, blue) falls at the same moment, because Q1 saturates and pulls the coil's low end to ground.
- F2b shows the switch-off edge: `RELAY_CMD` falls and `COIL_LOW` returns to +5 V. At the scope's longest setting (0.2 s/div) one screen covers about 4 s, less than the 5 s pulse, so the two edges are shown as separate captures.
- The firmware holds the relay for `DOOR_UNLOCK_DURATION_MS = 5000` ms, with no `delay()`. The superloop keeps scanning, logging and sending heartbeats during the pulse.

**F3 – Switch-off transient with and without the flyback diode.**
- Proteus's `RELAY` model has coil resistance (240 Ω) but no inductance, so deleting D1 in the submitted design produces no spike at all. For this figure only, a copy of the design was used with **100 mH added in series with the coil** (an assumed value; the submitted `.pdsprj` is unchanged).
- Scope: yellow = `RELAY_CMD`, 5 V/div; blue = `COIL_LOW` (Q1 collector), 20 V/div; 20 µs/div.
- (a) With D1: when Q1 turns off, `COIL_LOW` rises only to about one diode drop above +5 V, because the coil current circulates through D1.
- (b) Without D1: `COIL_LOW` spikes past 350 V and runs off the screen. This is an ideal-simulation figure; a real BC547 (V_CEO = 45 V) would break down long before that, which is exactly why every inductive load on the board has a flyback diode.
- Suggested caption: "Relay turn-off with and without the 1N4007 flyback diode (Proteus simulation, relay coil modelled as 240 Ω + 100 mH)."

**F4 – Coil voltage (DC voltmeter).**
- The voltmeter reads +4.41 V while the relay is energised (F4a) and 0.00 V when idle (F4c).
- F4b shows the same moment on the schematic: the relay contact has closed and the green "door" LED D2 is lit.

**F5 – Logic analyser: keypad row scan, I2C and UART.**
- Channels: A0–A3 = `ROW1`–`ROW4`, A4 = `SDA`, A5 = `SCL`, A6 = `MCU_TX`. Capture resolution 2.5 µs, about 0.13 ms/div.
- The firmware drives the four rows low one after another, for about 20 µs each, and reads the columns during each pulse.
- Right after the scan, SDA and SCL carry an I2C burst while `MCU_TX` is sending serial data. The capture was taken during a `DUMP`, so the burst is the firmware reading the audit log from the EEPROM.
- Between pulses the firmware leaves the rows Hi-Z, so on the analyser they float and look flat. **For this measurement only, 10 kΩ pull-ups were added on ROW1–ROW4 in a copy of the design.** The submitted `.pdsprj` does not have them.
- The scan task is scheduled every 5 ms (`TASK_KEYPAD_PERIOD_MS`). This figure shows the order of the scan, not its period.

**F6 – I2C debugger: one EEPROM write after a wrong PIN.**
- The 20-byte auth record is split at the 16-byte page boundary of the 24C04: 12 bytes at `0x04`, then 8 bytes at `0x10`.
- After each page write, the chip answers its address with NACK (`S A0 N P`) until its internal write cycle ends. This is ACK polling.
- Then one 8-byte audit record is written at `0xB8`: sequence number, timestamp, event `PIN_WRONG`, detail, CRC-8.
- The `S A0 A P` lines every 0.5 s are the idle bus health check.

**F7 – Virtual Terminal: heartbeats, `AUTH_REQ` and `DUMP`.**
- The terminal shows the 1 s `{"type":"HB",...}` heartbeats, with the state changing from `IDLE` to `PIN_ENTRY`, `UNLOCKED` and back to `IDLE`.
- After the correct PIN is entered, the MCU sends `AUTH_REQ` with the PIN length, the failure count, the lockout tier and the times between key presses (`dt`, in ms). The agent allowed the entry, and the MCU logged `GRANT`.
- The `DUMP` reply lists the newest 20 audit records with sequence number, time, event and detail, and ends with `--- END DUMP (20 records) ---`. The last record (seq 39) is the `GRANT` logged above.
- `DUMP` was sent from the agent and reached the MCU through COMPIM. This shows the link works in both directions, even though the terminal itself only listens.

**F8 – Fault injection: `I2C_CUT` open.**
- With the switch open, the LCD shows `FAULT: I2C/MEM` and the relay stays off. On the I2C debugger, every address byte gets a NACK, because the EEPROM no longer receives a clock.
- When the switch is closed again, the driver logs `EEPROM_RECOVERED` and the lock returns to `LOCKED / READY`.
- This is the live "sensor disconnect" demonstration (test T7).

**F9 – Agent link (bonus).**
- F9a shows the Python agent window, and F9b shows the Proteus Virtual Terminal in the same session.
- After boot, the agent prints the MCU's `BOOT` packet and audit records. The MCU logs `AGENT_ONLINE` as soon as the agent's `ACK` replies arrive.
- This proves the "seamless bidirectional Proteus link" the bonus requires.

### 3.3 Simulation notes

- **Speed.** With all instruments open, Proteus runs at about 1/3 to 1/7 of real time on our PCs. Firmware timers follow simulated time, which is shown in the status bar, so a 30 s lockout takes 1.5 to 3 minutes of wall-clock time.
- **Watchdog.** Proteus 8 switches the AVR watchdog off after its first kick (a known simulator bug). The demo hex is built with `PROTEUS_WDT_DEMO 1`, which arms the 1 s watchdog only for the `HANG` test (T11). Section 7 has the details.
- **Before every demo:** `I2C_CUT` must be closed and D1 fitted. If Proteus offers to restore an autosave, answer No.

---

### Figure files

| Figure | File | Status |
|---|---|---|
| F1 | `docs/figures/student1/F1_schematic.jpg` | Have |
| F2a / F2b | `docs/figures/student1/F2a_scope_relay_ON_edge.jpg`, `F2b_scope_relay_OFF_edge_after_5s.jpg` | Have |
| F3 | `docs/figures/student1/F3_flyback_with_vs_without_diode.jpg` (singles: `F3a_…`, `F3b_…`, `F3c_…`) | Have (20 Dec) |
| F4a / F4b / F4c | `docs/figures/student1/F4_voltmeter_relay_on_4.41V.jpg`, `F4b_relay_on_D2_and_voltmeter.jpg`, `F4c_voltmeter_idle_0.00V.jpg` | Have |
| F5 | `docs/figures/student1/F5_logic_analyser_row_scan_SDA_SCL_TX.jpg` (wider view: `F5b_…`) | Have (20 Dec) |
| F6 | Ada's I2C debugger capture (18 Dec) | **Get from Ada** |
| F7 | `docs/figures/student1/F7_virtual_terminal_HB_AUTH_REQ_DUMP.jpg` | Have (20 Dec) |
| F8 | `docs/figures/student1/F8_fault_injection_I2C_MEM.jpg` | Have (20 Dec) |
| F9a / F9b | `docs/figures/student1/F9_agent_link_AGENT_ONLINE.jpg`, `F9b_virtual_terminal_AGENT_ONLINE.jpg` | Have |
