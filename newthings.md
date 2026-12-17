# newthings.md: what each person still needs to add or change

Written on Dec 15, 2026. Based on the assignment PDF, the Project 8 roadmap and summary, and the repo `burki-dot/cmpe420` (main, commit `5af5792`).

Gate M2 is **Dec 16** and code freeze is **Dec 18**, so the items at the top of each list come first.

---

## 0. Does dropping the reed switch, the LEDs and the A2 debug pin cost us anything?

**No required item is lost, for either the base project or the bonus.** The evidence:

| What we drop | Is it in the assignment? | What still covers that part of the rubric |
|---|---|---|
| Reed switch + test T9 (forced door) | **No.** The Project 8 parts list (BOM) in the assignment is: ATMEGA328P, 4x4 KEYPAD-PHONE, I2C EEPROM 24C04, 5V relay, LM016L LCD, BUZZER, VIRTUAL TERMINAL. No door sensor. The reed switch came only from our own roadmap. | Safety (15 pts) asks for "abnormal sensor inputs, emergency stops, … watchdog resets". These are covered by the SDA-cut switch (T7, EEPROM disconnect), the stuck-key test (T8), the exit button on D2 (T10) and the watchdog (T11). The live demo needs "a dynamic fault (e.g., sensor disconnect)", and the SDA cut is exactly that. |
| Green and red LEDs | **No.** They are not in the BOM or the key tasks. | The LCD shows every state (granted, denied, locked, countdown). |
| A2 debug/timing pin | **No.** The rubric asks for "timing analysis" (FSM, 20 pts) and "proper connection of virtual instruments (Scope, Terminal, Meters)" (schematic, 25 pts). It does not ask for a debug pin. | The scope still goes on the relay (D12 and the coil), and that trace shows the 5 s unlock. The logic analyzer on the keypad rows shows the 5 ms scan period. The hash time can be measured in code instead (see Burak's item B2). |
| Bonus (+10) | The bonus needs a "seamless bidirectional Proteus link + autonomous reasoning, anomaly detection, or dynamic setpoint self-adaptation". | None of the dropped parts are used by the agent. The bonus depends on **COMPIM + com0com (Ilay)** and **`sentry_agent.py` (Ata, not written yet)**. The missing script is the real risk to the bonus. |

**Why we can't simply keep them:** `config.h` uses all 20 Uno pins (parallel LCD = 6 pins, keypad = 7, UART = 2, I2C = 2, relay, buzzer, exit button). Getting pins back would mean switching to a PCF8574 I2C LCD, which means rewriting Ada's LCD driver 3 days before the freeze. That is not worth it for parts the assignment doesn't ask for.

**One wording note:** the assignment says "4x4 KEYPAD-PHONE", but Proteus's KEYPAD-PHONE part is a 4x3 keypad (0–9, `*`, `#`). We use that exact part, so we match the BOM. If someone asks in the defense, that's the answer.

---

## 1. Ilay: Student 1, hardware and simulation

1. Install Proteus 8, Arduino IDE, Python 3 + pyserial and com0com.
2. Export the `.hex` (Sketch → Export Compiled Binary). **Nobody has compiled the firmware for the AVR yet.** If it fails, send the error to Ada and Burak.
3. Build the schematic exactly as in the `README.md` section 2 pin table. Add a RESET button (needed for T4) and an SPST switch in the SDA line (needed for T7).
4. Place the instruments:
   - Oscilloscope on D12 and the relay coil
   - Logic analyzer on the keypad rows and SDA/SCL
   - I2C debugger on the bus
   - Virtual Terminal on **TX only**
   - DC voltmeter across the relay coil
5. Dec 16: com0com COM1↔COM2 + COMPIM (COM1, 9600 8N1). Prove the link works in both directions with Ata's script.
6. Save `proteus/project8_secure_lock.pdsprj` and push it. Only you edit this file.
7. Update `proteus/README.md`: Virtual Terminal on TX only (not TX/RX), and no debug pin or reed switch.
8. Dec 17–18: take these screenshots:
   - Relay scope trace, with and without the diode
   - Logic analyzer on the keypad
   - I2C debugger showing writes and ACKs
   - DUMP on the Virtual Terminal
   - The SDA-cut fault
9. Dec 19–20: write report sections 2 and 3, make slides 1 and 2, and practise your 70 s and the S1 defense questions.

## 2. Ada: Student 3, drivers and interface

1. ✅ **Done (Dec 17):** `USE_MOCK_DRIVERS` is now `0` in `config.h`, and the new hex in `proteus/` uses the real drivers. The RAM bug is fixed too: 87% → 36% (see `CHANGES.md`).
2. **Add a `HANG` debug command** to the UART parser (it runs `while(1);`). Put it behind a debug `#define`. Roadmap test T11 needs it to prove the watchdog resets the MCU.
3. **Add a `WDT_RESET` event code**, so that `DUMP` prints it. It doesn't exist yet: the event list in `interfaces.h` has BOOT but no WDT_RESET. Do this together with Ata's item A3.
4. Optional: `TIME <epoch>` is still not implemented. It's in the roadmap, but the assignment doesn't require it.
5. Write report section 5 and slide 4.

## 3. Burak: Student 2, FSM and algorithm

1. ✅ `USE_MOCK_DRIVERS 0` is done (Dec 17, see Ada's item 1). Note: `fsm.cpp` now uses `FS("...")` for fixed text and no longer has `deny_line1/2`; the logic is unchanged.
2. **Timing budget without the A2 pin:** measure the hash + compare time with `micros()` and print it, for example in `STATUS`. Put the real numbers in the report's timing table, and drop "A2 debug pin" from it.
3. The roadmap says to enrol over the first 10 entries, but `sentry_model.py` uses 5 (`DEFAULT_ENROLL_SAMPLES = 5`). Either choice works. Make the report say what the code does.
4. Make sure the report and slide 3 use the repo protocol (`AUTH_REQ` / `ALLOW` / `OTP` / `LOCKOUT`), not the roadmap's (`AUTH` / `LOCKLVL` / OTP hash).
5. Write report section 4 and slide 3. Co-own section 6 (the agent) with Ata.

## 4. Ata: Student 4, QA, safety and agent (most urgent: needed for Gate M2 on Dec 16)

1. **Write `ai_agent/sentry_agent.py`.** It doesn't exist yet, and **the bonus depends on it.**
   - Open COM2 at 9600 baud, with a reader thread.
   - Reply `{"cmd":"ACK"}` to every `HB`.
   - On `AUTH_REQ`, call `sentry_model.evaluate_auth_request()` and send its line back.
   - Print the OTP in a "phone" window.
   - Write every decision to `agent_log.csv`.
   - The usage example is in `ai_agent/README.md`.
2. **Pass typed commands through to the board.** Whatever is typed in the agent console (`DUMP`, `STATUS`) must be sent to the board. The Virtual Terminal is listen-only, so this is how Ada's DUMP demo gets its input.
3. **Watchdog: change `WDTO_2S` to `WDTO_1S`** in the `.ino`, as the roadmap's 1 s spec says. Also **read `MCUSR` before clearing it**, and log `WDT_RESET` at boot when WDRF was set. Right now it is cleared without being read. This is needed for T11 and the rubric's "independent watchdog resets".
4. Optional, from the roadmap: move the watchdog and exit-button ISR code from the `.ino` into `safety.cpp`.
5. **Update the test plan:**
   - Remove T9 (forced door, no reed switch).
   - Remove the A2 scope trace.
   - T7 = SDA-cut switch.
   - T11 = `HANG` command.
   - Update invariant I6: the OTP code goes over UART in plain text and is checked on the MCU. Call this a simulation shortcut in the defense.
6. Run T1–T14 (minus T9) on Ilay's schematic, file bugs, keep the LLM logbook (at least 2 real cycles), and assemble the report and the zip.
7. In the zip list, use the real file names: `proteus/project8_secure_lock.pdsprj` and `firmware/project8_secure_lock/`, not `AccessLock`.

## 5. Everyone

- Ask the instructor whether the live demo counts inside the 5 minutes.
- Write your own report section and slide by Dec 19, then do 3 timed rehearsals.
