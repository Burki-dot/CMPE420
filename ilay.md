# Ilay — Student 1 (Hardware & Simulation Architect): what I did

Project 8: Secure Keypad Access Lock + Context-Aware Sentry Agent. This list covers 15–20 December 2026. It is based on the repo history, the project's work threads and today's work. I worked with an AI assistant as a copilot, which often operated Proteus on my PC under my direction.

## 1. Planning and scope (15 Dec)
- Re-read the assignment, the Project 8 roadmap and summary, and the whole repo. Then compared the roadmap against the code and listed the conflicts: the pin map, mock drivers, the agent protocol and Virtual Terminal wiring. The decision was to build to the repo (`config.h`), not the roadmap PDF.
- Checked that dropping the reed switch (T9), the status LEDs and the A2 debug pin removes nothing the assignment or the bonus requires. The Project 8 parts list doesn't contain them, and all 20 Uno pins are already in use.
- Wrote `newthings.md`, the per-teammate to-do list and scope check ([PR 1](https://github.com/Burki-dot/CMPE420/pull/1), merged 17 Dec).
- Wrote `student1_guide.md`, a step-by-step guide for my role (schematic blocks, instruments, com0com/COMPIM, screenshots F1–F9, report and slides).
- Pointed out that the Virtual Terminal must only listen on TX. Otherwise two drivers fight on the MCU's RX line.

## 2. Tools and first firmware build (15 Dec)
- Installed Python 3.14 + pyserial 3.5, Arduino IDE 1.8.19 and the signed com0com driver (port pair `CNCA0 ↔ CNCB0`). Proteus 8 was already installed.
- Set `USE_MOCK_DRIVERS 0` and exported the **first-ever AVR build** of the team's firmware (21240 B flash). The build warned that **RAM was at 87%**. I reported this to the team, and it later turned out to be the crash bug that Ada fixed (87% → 36%).

## 3. Proteus schematic (`proteus/project8_secure_lock.pdsprj`, 15–16 Dec)
- Created the project and built the full schematic to the `config.h` pin map:
  - **MCU:** ATmega328P, 16 MHz, CKSEL external crystal, hex loaded by relative path.
  - **Keypad:** `KEYPAD-PHONE` (4×3), rows PD4–PD7, columns PB0–PB2.
  - **LCD:** `LM016L` in 4-bit mode (RS PB3, E PD3, D4–D7 PC0–PC3, RW to GND). Fixed two wiring mistakes in it: RS was grounded, and the RW ground wire touched E.
  - **I2C EEPROM:** 24C04 with 4.7 kΩ pull-ups, E1/E2/WC to GND.
  - **Relay driver:** PB4 → 1 kΩ → `BC547`, 5 V `RELAY`, `1N4007` flyback diode, green "door" LED + 330 Ω on the NO contact.
  - **Buzzer** on PB5, **EXIT** button on PD2 (INT0), **RESET** button with a 10 kΩ pull-up.
  - **COMPIM** on `CNCA0`, 9600 8N1. Virtual Terminal on TX only.
  - AVCC tied to POWER. Leftover probes removed. Sheet enlarged to A3.
- Drew **six labelled blocks**: `MCU + LCD`, `INPUTS: KEYPAD`, `INPUTS: EXIT + RESET`, `I2C BUS (EEPROM)`, `POWER STAGE: RELAY DRIVER + BUZZER`, `COMMS (UART / COMPIM)`.
- **Debugged the EEPROM:** the lock booted into `SAFE_FAULT`. The `24C04A` model held corrupt data from earlier runs, so I swapped in the pin-compatible `M24C04` model and cleared the simulated memory.
- **Moved the fault-injection switch from SDA to SCL.** On SDA, Proteus would not pass the EEPROM's ACK through the switch: the I2C debugger showed "?", and the lock faulted even with the switch closed. On SCL, with a new 10 kΩ pull-up (R6) on the EEPROM side, the bus works when the switch is closed. Opening it puts the lock into `SAFE_FAULT` with `FAULT: I2C/MEM`, and closing it recovers. Renamed the switch to `I2C_CUT`.
- **Instruments:**
  - Oscilloscope: A = `RELAY_CMD`, B = `COIL_LOW`, set to DC coupling (it was on AC).
  - DC voltmeter across the coil.
  - Logic analyser: `ROW1–4`, `SDA`, `SCL`, `MCU_TX`.
  - I2C debugger on `SDA`/`SCL`.
  - Virtual Terminal.
- Ran the electrical rules check. Only harmless warnings remained.

## 4. Simulation tests (16 and 18 Dec)
- **Correct PIN `1234#`:** relay on, green LED lit, `GRANT`/`UNLOCKED` sent, relocked after 5 s.
- **EXIT (emergency exit):** `EMERGENCY EXIT / Door Open`, relay on, back to `LOCKED / READY` after 10 s.
- **Voltmeter:** 0.00 V idle and **+4.41 V** with the relay on, so Q1 is saturated.
- **Logic analyser:** I2C and TX activity are visible. The keypad row pulses are too short for the coarse setting.
- **Found the firmware RAM crash in Proteus** (writes outside RAM from PC 0x06FA after the PIN hash) and reported it with a screenshot (`NOTE_firmware_RAM_bug_after_PIN.jpg`).
- **Bonus link (Gate M2):** with Proteus on `CNCA0` and PuTTY on `\\.\CNCB0`, the 1 s heartbeat arrived and `STATUS` got a reply. The link works in both directions.
- **18 Dec, with the new hex:**
  - Replaced the hex on my PC with the 18 Dec `PROTEUS_WDT_DEMO` build (21864 B).
  - Confirmed my `.pdsprj` is byte-identical to the repo's, and that the hex path, COMPIM (`CNCA0`, 9600 8N1) and `I2C_CUT` (closed) are correct.
- **T11 (watchdog) passed on my PC:** after `HANG` the heartbeats stopped, the Simulation Log showed "[AVR WATCHDOG] Timer expired" at 21.2 s, then a new `BOOT` and `WDT_RESET`, and `DUMP` ended with `BOOT` → `WDT_RESET`. This also showed that Ata's failed run was caused by the old hex.
- **Agent link test:** ran `sentry_agent.py` against Proteus. The agent received `BOOT` and the audit records, and the board logged `AGENT_ONLINE` from the agent's `ACK`s, so both directions work. Found that Python on Windows needs the port written as `\\.\CNCB0`, and added **`run_agent.bat`**, which starts the agent on the right port with one double-click.
- **`STATUS`** after PIN tests: `stack_min_free = 919 B`.

## 5. Report figures
| Figure | What it shows | Taken |
|---|---|---|
| F1 | Whole schematic with the six labelled blocks | 16 Dec |
| F2a / F2b | Scope: relay on edge, off edge ~5 s later | 18 Dec |
| F3 | Flyback with vs without the diode | 20 Dec |
| F4 / F4b | Voltmeter +4.41 V; relay on with the green LED | 16 Dec |
| F5 | Logic analyser: SDA/SCL and TX | 16 Dec |
| F7 | Virtual Terminal `DUMP` (T11 set) | 18 Dec |
| F9 | Agent console + Proteus, `AGENT_ONLINE` | 18 Dec |
| T11_1–T11_5 | Full watchdog test sequence | 18 Dec |
| STATUS | `stack_min_free = 919 B` | 18 Dec |

**F3 note (20 Dec):** Proteus's `RELAY` model has coil resistance (240 Ω) but no inductance, so deleting the diode shows nothing. F3 was taken on a **copy** of the design with **100 mH added to the coil**:
- With the diode, `COIL_LOW` stays just above 5 V.
- Without it, the spike passes 350 V.

The submitted design was checked before and after and is unchanged.

**Folders:**
- All figures are collected in **`423_final_ss`** on my Desktop: 20 screenshots plus an `INDEX.txt`, copies only.
- They are also in the repo under `docs/figures/student1/`.

**Still missing:** F6 (I2C debugger write). Ada captured it on 18 Dec. F8 (`FAULT: I2C/MEM`) was captured on 20 Dec during the final Proteus check.

## 6. Documentation, report and slides
- `proteus/README.md`:
  - 16 Dec: listen-only Virtual Terminal, `CNCA0`/`CNCB0`, `I2C_CUT` on SCL, instrument readings.
  - 20 Dec: replaced the old wrong checklist and corrected the I2C debugger line (the saved schematic does have one).
  - Pushed with the `.pdsprj` and hex in [PR 2](https://github.com/Burki-dot/CMPE420/pull/2), merged 17 Dec.
- `yapilmasigerekenler.md`: started the team to-do list (in PR 2), and updated my section on 20 Dec.
- **Report sections 2 and 3** (`docs/report_student1_sections.md`):
  - Section 2: architecture, pin map, and the electrical design math (base current, Vce(sat), pull-up sizing, flyback, why SCL).
  - Section 3: the instrument table and F1–F9 with what each proves.
- **Slides 1 and 2** (`docs/slides_1_2_student1.pptx` / `.pdf`), plus my **70-second talk and defense answers** (`docs/slides12_and_defense_student1.md`).
- All of the 20 Dec work is in [PR 3](https://github.com/Burki-dot/CMPE420/pull/3).

## 7. Final checks (20 Dec)
- Went through the whole repo against the assignment and wrote a per-person final checklist (`final_check_dec20.md`).
- Re-ran the PC tests: drivers 47/47, model 7/7, agent 6/6.
- Flagged for the team:
  - T11 was still "Bekliyor" in Ata's docs; marked as passed on 20 Dec.
  - The `file:///C:/Users/atamt/...` link in report section 8.
  - 927 vs 919 B stack in the docs.
  - The mixed Turkish/English report.
  - The demo timing risk (Proteus runs 3–7× slower than real time).
