# CHANGES

## 2026-12-20: Final-check doc fixes (Ilay, Student 1)

**Files:** docs and README only. No firmware, hex, Python or `.pdsprj` change.

- **T11 marked passed** in `docs/threat_model_and_safety.md` and `docs/report_student4_sections.md` (it passed on 18 Dec on two PCs). The T11 screenshots are now in `docs/figures/t11/`, and logbook cycle 2 points to them.
- **Broken links:** the `file:///C:/Users/atamt/...` links in `docs/llm_logbook.md` and `docs/report_student4_sections.md` now use relative paths.
- **README:**
  - the I2C debugger is in the saved schematic;
  - the 919 B free-stack figure is described as measured after PIN checks on 18 Dec, with its screenshot in `docs/figures/`;
  - the deliverables table and repository layout now list the Student 1 report sections, slides and figures.
- **Live Proteus check (20 Dec, copy of the design, repo hex):** correct PIN, three wrong PINs with the 30 s lockout, `STATUS`, `DUMP`, `HANG`, `I2C_CUT` open and closed, the exit button and the agent link all worked.
- **F8** (`FAULT: I2C/MEM`) captured in that session and added to the Student 1 report files.
- **Slide 1:** the two-way arrows now show correctly in PowerPoint, and the UART label no longer sits on an arrow.

## 2026-12-20: Student 1 report sections, slides 1–2 and Proteus README cleanup (Ilay, Student 1)

**Files:** `docs/` and `proteus/README.md` only. No firmware, hex, Python or `.pdsprj` change.

- **`docs/report_student1_sections.md`:** Section 2 (architecture, pin map, electrical design: relay driver, flyback diode, I2C pull-ups, why `I2C_CUT` is on SCL) and Section 3 (instrument table, F1–F9 with what each proves), for Ata to merge into `report.pdf`.
- **`docs/slides_1_2_student1.pptx` / `.pdf`:** slides 1 (architecture) and 2 (schematic + instruments).
- **`docs/slides12_and_defense_student1.md`:** 70-second talk and defense answers.
- **`docs/figures/student1/`:** F1, F2a/F2b, F3, F4/F4b, F5, F7, F9.
- **`proteus/README.md`:** the old checklist at the top said the Virtual Terminal sits on TX/RX, the cut switch is on SDA and COMPIM uses COM1; all three were wrong and are replaced by the real setup. The "I2C Debugger: not in the saved schematic" line was also wrong: the saved file has one at the far left, connected by the `SDA`/`SCL` net labels (visible in F1 on 16 Dec and in the 18 Dec scope screenshots). Added a note on how F3 was taken (copy of the design, 100 mH added to the coil).
- **F3 (20 Dec):** flyback with/without diode, taken on a copy of the design with 100 mH in series with the relay coil, because Proteus's `RELAY` model has no inductance. The submitted `.pdsprj` is unchanged. Files in `docs/figures/student1/F3_*.jpg`.
- **`ilay.md`:** everything Student 1 did, 15–20 Dec.
- **`yapilmasigerekenler.md`:** Student 1 list updated. Only F6/F8 (from Ada) remain.

## 2026-12-18: Student 2 final report sections, vector TEFSM figure & Slide 3 (Burak, Student 2)

**Author:** Burak (Student 2: Core Algorithm & FSM Engineer). **Files:** `docs/` only (no firmware, hex, Python, or Proteus files touched).

- **`docs/report_student2_sections.md`:** Ready-to-assemble **Section 4 (~2 pages: 11-state Moore TEFSM architecture, full transition table incl. `WDT_RESET` & `I2C_CUT` on `SCL`, 5 math models, and superloop timing budget verified via the relay trace `PB4`/`COIL_LOW` & Logic Analyzer with `A2` removed)** plus **Section 6 parameter summary table** (`DEFAULT_ENROLL_SAMPLES = 5`, `36%` SRAM / `stack_min_free = 927 B`) for **Ata** to merge into `report.pdf`.
- **`docs/tefsm_11states_diagram.svg` & `docs/project8_tefsm_11states.drawio`:** High-resolution vector SVG figure (ready to drop directly into `report.pdf` and Slide 3) and updated draw.io source matching the frozen Dec 18 firmware.
- **`docs/slide3_and_defense_student2.md` & `docs/fsm_and_math_model.md`:** Synced with `1.0 s` `WDTO_1S`, `756 B` (`36%`) SRAM, `927 B` free stack, and live Proteus lockout/recovery observations.

## 2026-12-18: Proteus evidence session, T11 passed, no project files changed (Ada, Student 3)

**Author:** Ada (Student 3). **Files changed in git:** none by this session itself (the cleanup below and the README fix are separate entries). **Affects:** Ilay (Proteus project), Ata (T11 status, report), Burak (FYI on FSM behaviour).

### What I did in `proteus/project8_secure_lock.pdsprj`, and how it is left
- **Ran the simulation** with the hex in `proteus/` (the `PROTEUS_WDT_DEMO 1` build, "Read total of 21864 bytes").
- **Temporarily added an I2C DEBUGGER** (Virtual Instruments mode): SDA wired to the SDA net at R1, SCL wired to the MCU side of `I2C_CUT`. Captured the writes, then **stopped the simulation and undid all three edits with Ctrl+Z** (debugger + 2 wires). The schematic is exactly as before.
- **Never saved.** If Proteus asks to save the project, answer **No**. `git status` shows the `.pdsprj` unchanged.
- **Opened and closed `I2C_CUT`** for the fault screen; it is **closed again**.
- **Proteus autosaved** the temporary state to `proteus/Project Backups/project8_secure_lock [Autosaved].pdsprj` (on Ada's PC only). Added `Project Backups/` to `.gitignore` so it is never committed. If Proteus offers to restore an autosave, answer **No**.
- **Moved the oscilloscope and logic analyser pop-up windows** to the right edge of the screen. This is only window position, not part of the schematic.

### Results
- **T11 passed in Proteus:** after `HANG`, the Simulation Log shows "[AVR WATCHDOG] Timer expired – processor will be reset" (5.67 s), then a new `BOOT`, and `DUMP` shows `seq=44 evt=WDT_RESET det=1` after `seq=43 BOOT`. No "setup sequence timed out" warnings.
- **I2C debugger capture of one wrong PIN:** auth copy A is split at the 16-byte page boundary (12 B at `0x04`, then 8 B at `0x10`); after each write the chip NACKs (`S A0 N P`) until its write cycle ends (ACK polling); then one 8-byte audit record at `0xB8` (`00 3A | 00 00 0A | 03 | 01 | 07` = seq 58, t = 10 s, `PIN_WRONG`, detail 1, CRC-8). The `S A0 A P` lines every 0.5 s are the idle bus check.
- **LCD screens captured:** ready, masked PIN, `ACCESS DENIED / Attempt 1 of 3`, `LOCKED [Tier 1]` countdown, `FAULT: I2C/MEM`, `CADENCE ALERT!` (agent OTP, R = 2.00), `ACCESS GRANTED`.
- **Behaviour seen, FYI for Burak (FSM), no change made:**
  - The 3rd wrong PIN goes straight to the lockout screen; there is no "Attempt 3 of 3" screen.
  - Keys pressed while `ACCESS DENIED` is shown (1.8 s) are ignored.
  - After an I2C fault during a lockout, the lockout comes back from EEPROM (I4 holds) but its countdown restarts at the full 30 s, because the elapsed time is not stored. This is safe (never shorter), just worth knowing for the defense.
- **Simulation speed:** with all instruments open, Proteus ran at about 1/3 to 1/7 of real time, so a 30 s lockout took about 1.5–3 minutes. Plan the live demo around this.

### Doc fixes in this entry
- `proteus/README.md` (Ilay's): the line "I2C Debugger on SDA/SCL" was wrong; the saved schematic has none. Now says so, and how it was used temporarily. Also a note about the autosave folder.
- `yapilmasigerekenler.md`: a notices section for Ilay, Ata and Burak, and the Dec 18 items ticked.
- `.gitignore`: `Project Backups/`.

### Where the evidence is
Screenshots, the report section 5 draft and slide 4 are in Ada's private folder (`ada/`, git-ignored). Ada sends them to Ata (report + T11) and to whoever builds the deck (slide 4).

## 2026-12-18: Light cleanup of `drivers_hw.cpp`, no behaviour change (Ada, Student 3)

**Author:** Ada (Student 3). **File:** `drivers_hw.cpp` only.

- Two comments said the cut switch is on SDA. `I2C_CUT` is on **SCL**; they now say "a cut bus".
- Bare numbers got names (same values): `EXT_I2C_CLOCK_HZ` (100 kHz), `EXT_WIRE_TIMEOUT_US` (3000), `EXT_READ_CHUNK` (16), `EXT_BLOCK_SIZE` (0x100), `EXT_MAGIC_LEN` (3), `KEY_FIFO_SLOTS` (4), `LCD_COLS`/`LCD_ROWS` (16/2), `UART_RX_LINE_LEN` (64), `UART_RX_BUDGET` (32).
- **Proof:** the rebuilt hex is byte-for-byte identical to `proteus/project8_secure_lock.hex` (21864 B flash, 756 B RAM). Nothing to retest; the hex in `proteus/` was not touched.

## 2026-12-18: `PROTEUS_WDT_DEMO` flag, so T11 can be shown in Proteus (Ada, Student 3)

**Author:** Ada (Student 3). **Files:** `config.h`, `safety.cpp` (Ata's), `interfaces.h`, `drivers_hw.cpp`, stubs in both PC testers.

### Problem
In Proteus, `HANG` froze the board (heartbeats stopped), but the 1 s watchdog never reset it. The firmware is correct for a real chip: the hex writes `WDTCSR` = `0x18`, then `0x0E` (WDE, 1 s).
Cause: a known Proteus bug ([Proteus_WatchDogAtmega88p_test](https://github.com/AndreiCherniaev/Proteus_WatchDogAtmega88p_test), Proteus 8.13): after `wdt_enable()`, **any** further watchdog instruction (`WDR`, `wdt_reset()` or a second `wdt_enable()`) switches the watchdog off for good. Our loop kicks it every pass, so in Proteus it died on the first pass.

What I tried first and dropped:
1. Re-arming with `wdt_enable()` on every kick. With interrupts on, Proteus ran the Timer0/UART ISR inside the 4-cycle timed sequence ("Watchdog timer setup sequence timed out" at PC `0x0040`/`0x004C`), and the half-written `WDTCSR` left WDE on at 16 ms.
2. The same with interrupts off: no more warnings, but still no reset, which matches the bug (a second `wdt_enable()` also kills it).

### Fix: `PROTEUS_WDT_DEMO` in `config.h`, **1 in the demo hex**
- **1 (Proteus):** the watchdog is not armed at boot and not kicked. `HANG` calls the new `safety_wdt_arm_for_hang()`, which arms it once (1 s, interrupts off) and freezes. Proteus then resets the board; `MCUSR.WDRF` is read at boot and `WDT_RESET` goes into the audit log. `wdt_disable()` at boot only runs after a watchdog reset (then it is needed, because the watchdog keeps running at 16 ms).
- **0 (real ATmega328P):** Ata's original code: armed at boot, kicked every loop pass. A build with `-DPROTEUS_WDT_DEMO=0` is **byte-for-byte identical** to the Dec 17 hex.
- **Trade-off, say it in the report:** in the demo hex the watchdog only demonstrates the reset; it doesn't supervise the normal loop. In Proteus it couldn't anyway, because of the bug.
- **Defense line:** "Proteus 8 disables the AVR watchdog on its first kick, a known simulator bug. So in the simulation we arm it only for the hang test; on hardware it supervises the loop."
- **Cost:** RAM 756 B (36%), flash 21864 B (67%), no warnings in project files. New hex in `proteus/`.

**Ata:** please review, since `safety.cpp` is your module, and run T11 on your PC (see `yapilmasigerekenler.md`).

---
## 2026-12-17: `HANG` debug command and `WDT_RESET` audit event for test T11 (Ada, Student 3)

**Author:** Ada (Student 3: Peripherals & Interface)

T11 needs a way to freeze the MCU on purpose, then proof that the 1 s watchdog reset it. Ata's `safety.cpp` already read `MCUSR` at boot and sent a live `WDT_RESET` UART message, but the reset was not saved in the audit log, and the firmware had no `HANG` command.

### What changed
- **`interfaces.h`:**
  - New event code `EVT_WDT_RESET = 0x0F`.
  - `safety_was_wdt_reset()` is now declared in the Student 4 API section. It's Ata's function, unchanged, so the FSM can call it.
- **`drivers_hw.cpp` (Ada):**
  - New flag `DEBUG_HANG_CMD`, **1 in the demo hex**.
  - With it on, the UART line `HANG` prints `{"type":"EVENT","evt":"HANG","val":1}`, then enters `for(;;)` without kicking the watchdog. The board resets after 1 s.
  - `DUMP` now prints the label `WDT_RESET`.
- **`fsm.cpp` (Burak), `BOOT` state:** after the `BOOT` record, if `safety_was_wdt_reset()` is true, it appends `EVT_WDT_RESET` to the audit log. A flag makes sure this happens only once per boot, even if `BOOT` runs again after a SAFE_FAULT recovery.
- **`drivers_mock.cpp`:** `WDT_RESET` label added.
- **PC testers:** `pc_fsm_sim.cpp` and `driver_test.cpp` got a `safety_was_wdt_reset()` stub that returns false. The fake `Serial` got an empty `flush()`.

### Why `HANG` is on in the demo hex
- **One hex:** the Proteus project we hand in has one hex, so with `HANG` off, T11 couldn't be shown. The flag keeps the roadmap's "debug build" idea: for a real product, set `DEBUG_HANG_CMD` to 0.
- **Safe to leave on:**
  - A reset never opens the door: the relay is off at boot.
  - An active lockout survives the reset, because it's stored in EEPROM.
  - The reset itself shows up as `WDT_RESET` in `DUMP`.
- **`DEBUG_SERIAL_KEYS` stays 0.** That flag lets the UART type keypad keys, which would be a real backdoor.

### T11 in Proteus
1. Type `HANG` in the Virtual Terminal (or in Ata's agent console).
2. About 1 s later, the board reboots. The UART shows the live `{"type":"EVENT","evt":"WDT_RESET","val":1}` from `safety.cpp`.
3. Type `DUMP`. The log shows `BOOT`, then `WDT_RESET`.

### Cost and check
- **RAM:** 756 B (36%), +1 B for the once-per-boot flag.
- **Flash:** 21866 B (67%).
- Real and mock builds compile with no warnings. The strings `HANG` and `WDT_RESET` are in the new hex in `proteus/`.
- **Not run yet in Proteus or the PC tests** (no `g++` here).

---

## 2026-12-17: Stack measurement in `STATUS` (Ada, Student 3)

**Author:** Ada (Student 3: Peripherals & Interface)

This follows the RAM fix below. The compiler only reports the RAM used by global variables (755 B, 36%). It can't tell how deep the stack really goes, so the board now measures that itself.

### How it works ("stack painting")
1. At boot, before `main()`, `stack_paint_init()` fills all free RAM (from the end of the globals up to the top of RAM, now 1292 B) with the pattern `0xC5`. It runs in the `.init3` startup section, uses only registers, and takes about 0.3 ms.
2. As the program runs, the stack grows down into that area and overwrites the pattern.
3. `STATUS` counts how many pattern bytes are still untouched from the bottom. That is the **smallest free RAM since reset** (the "high-water mark").

Example reply (only the last field is new):
```
{"type":"STATUS","st":"IDLE","tier":0,"agent":0,"eeprom":"24C04","stack_min_free":1050}
```
Peak stack use = 1292 − `stack_min_free`. (It was 1293 before the `HANG` change, which added a 1-byte flag.)

### Cost and effect
- **RAM:** 0 B (still 755 B, 36%).
- **Flash:** +86 B (21734 B, 67%).
- **Timing:** nothing blocks. The count runs only when someone types `STATUS`, and takes under 1 ms.
- **Files:** only `drivers_hw.cpp`, and only on AVR. The PC driver test still gets the old `STATUS` line.
- **Ata:** no change needed. `sentry_agent.py` reads `STATUS` with `pkt.get(...)`, so it ignores the new field. The painting doesn't touch `MCUSR`, so the watchdog-reset check in `safety.cpp` still works.

### Limits
- It only measures paths that actually ran. Run the heavy cases before reading it.
- It starts over after any reset (power, watchdog).
- It assumes no `malloc`. Our firmware has none.

### How to use it (Ilay, for the report)
In Proteus, run a right PIN, a wrong PIN, a lockout, an OTP (with the agent) and `DUMP`. Then type `STATUS` in the Virtual Terminal and take a screenshot of `stack_min_free`.

### Check
- Builds with no warnings.
- `avr-objdump` shows the fill loop placed between the stack setup and `__do_copy_data`, writing from `0x03F3` to `0x08FF` with registers only.
- The new hex is in `proteus/`.
- **Not run yet in Proteus.**

---

## 2026-12-17: RAM fix (87% → 36%) and real-driver hex (Ada, Student 3)

**Author:** Ada (Student 3: Peripherals & Interface)

This fixes the urgent RAM bug from `yapilmasigerekenler.md`. The real-driver build used **1789 / 2048 bytes of RAM (87%)**, and the board crashed after any PIN check. The SHA-256 code needs stack space, and only 259 bytes were left.

**Cause:** about 1 KB of fixed text (LCD lines, state and event names, JSON keywords, `snprintf` formats). On AVR, every `"..."` is copied from flash into SRAM at boot.

**Fix:** all fixed text now stays in flash.

| Build | RAM before | RAM after | Flash |
|---|---|---|---|
| Real drivers (`USE_MOCK_DRIVERS 0`) | 1789 B (87%) | **755 B (36%)** | 21648 B (67%) |
| Mock drivers | — | 585 B (28%) | 16816 B (52%) |

Step 1 (text into flash) gave 877 B (42%). Step 2 (the small cuts below) gave 755 B (36%).

### What changed
- **`interfaces.h`:** new `fstr_t` type and `FS("...")` macro. On AVR, `FS` puts text in flash (`PSTR`) and gives it a type the compiler can tell apart from RAM strings. Also new helper macros `SNPRINTF_FS`, `STRSTR_FS`, `STRCMP_FS`, `FS_COPY` and `FS_CHAR` (`snprintf_P`, `strstr_P`, ...). **On the PC testers they all fall back to plain `const char*` / `snprintf` / `strstr`, so the PC code works the same as before.**
- **API (affects everyone who calls these):**
  - `uart_send_event_notice(fstr_t name, int32_t value)`: call it like `uart_send_event_notice(FS("PIN_WRONG"), 1)`.
  - `uart_send_heartbeat(fstr_t state_name, uint8_t tier)`.
  - `fsm_get_state_name()` now returns `fstr_t`.
  - `lcd_set_lines()` has two extra AVR versions that take flash text: `(fstr_t, fstr_t)` and `(fstr_t, const char*)`. The RAM version is unchanged.
- **`fsm.cpp` (Burak):** all LCD texts, event names, state names and `snprintf` formats now use `FS(...)` / `SNPRINTF_FS(...)`. `enter_denied`, `register_failure` and `render_masked_input` take `fstr_t` for their fixed text. **The logic is unchanged.**
- **`drivers_hw.cpp`, `drivers_mock.cpp`:** the audit event labels, driver event notices, and the `DUMP` / `STATUS` / agent JSON keyword checks now read from flash.
- **Step 2, more cuts (−122 B):**
  - **Denial text buffers removed from `FsmContext` (−34 B, Burak):** `deny_line1` / `deny_line2` were a second copy of what the LCD driver already buffers. `enter_denied()` now writes straight to the LCD after the transition. What the screen shows is unchanged.
  - **No switch tables in RAM (−50 B):** GCC turned `fsm_get_state_name()` and `audit_event_label()` into pointer tables in SRAM (`CSWTCH`). A new `NO_SWITCH_TABLE` attribute in `interfaces.h` keeps them as plain compare code.
  - **Keypad pin and key tables moved to flash (−19 B):** they now use `ROM_TABLE` / `ROM_BYTE()`.
  - **Key FIFO shrunk from 8 to 4 slots (−20 B):** keys are debounced over 20 ms and the FSM pops them every 20 ms, so more than one key never waits.
- **Not changed on purpose:**
  - The 64-byte UART line buffer, because the agent protocol (Burak's and Ata's `< 64` byte limit) depends on it.
  - The Serial (157 B) and Wire (~200 B) libraries. They are now the biggest RAM users, and replacing them this close to the deadline is too risky.
- **`config.h`:** `USE_MOCK_DRIVERS` is now **`0`** (real drivers by default).
- **`proteus/project8_secure_lock.hex`:** rebuilt with the real drivers (Arduino AVR core 1.8.8, board `arduino:avr:uno`).

### Check
- Both the real and mock builds compile with **no warnings**. `avr-objdump` shows no text left in `.data`.
- **Not run yet:**
  - The PC harnesses (`driver_test`, `pc_fsm_sim --selftest`), because there is no `g++` on my PC. Please run them if you have it.
  - Proteus.

### Notes for the team
- **Ilay:** the new hex is in `proteus/`. Please retest, then take F2 (unlock pulse) and F6 (EEPROM write).
- **Everyone:** for new fixed text in firmware, use `FS("...")` instead of a bare `"..."`, or RAM fills up again.

---

## 2026-12-15: Biometric risk/EMA model (`sentry_model.py`) & full report math (Burak, Student 2)

**Author:** Burak (Student 2: Core Algorithm & FSM Engineer)

- **`ai_agent/sentry_model.py`:** Implemented the roadmap's biometric cadence anomaly scorer ($s$), contextual risk equation ($R = w_1 s + w_2 \cdot \text{fails} + w_3 \cdot \text{off\_hours}$), sub-45 ms bot detection, 4-digit CSPRNG OTP generation (`secrets`), and post-grant EMA profile adaptation ($\alpha = 0.1$). Enforces `< 64` byte UART command lines (`ACK`, `ALLOW`, `OTP`, `LOCKOUT`) matching Ada's `drivers_hw.cpp`. All **7 self-tests pass** (`python ai_agent/sentry_model.py --selftest`).
- **`ai_agent/README.md`:** Updated stale `Fail-Closed / GRANT` notes to match the current `HB -> ACK`, `ALLOW / OTP / LOCKOUT` (`1.5 s` window) firmware protocol, with a ready-to-use integration snippet for **Ata** (`sentry_agent.py`).
- **`docs/fsm_and_math_model.md`:** Added the full 11-state transition table and all 6 report math models (900 s capped exponential back-off, 4.17 h vs 17.5 d brute-force proof, RL relay coil differential equation, 274-year 24C04 wear-leveling endurance, SHA-256 constant-time check, EMA adaptation, and `millis()` 49.7-day wrap-around proof).

---

## 2026-12-13: Real hardware drivers, `drivers_hw.cpp` (Ada, Student 3)

**Author:** Ada (Student 3: Peripherals & Interface)

I wrote the real drivers that replace the mock. They are switched on with `#define USE_MOCK_DRIVERS 0` in `config.h`. Until the Proteus schematic is ready, the default stays `1` (mock).

**Check:** I wrote a PC test harness, `tools/pc_driver_tester/`. It compiles the **real** `drivers_hw.cpp` against fake Arduino / Wire / EEPROM / LCD headers. The fakes simulate a 24C04 that behaves like the real chip: 16-byte page wrap, a 5 ms write cycle during which it NACKs, and an SDA-cut switch. All **47 checks pass**, and Burak's FSM self-test still passes all 30. Built with MSVC. I could **not** build the sketch for the AVR because the Arduino toolchain isn't installed here. The PC harness checks the logic, but not AVR-specific details, so the first Proteus run is still the real test.

### What the driver does

| Part | Implementation | Roadmap test |
|---|---|---|
| **Keypad (4x3)** | Scanned every 5 ms with one row driven LOW at a time. A key counts after 20 ms stable (4 scans). Only the press edge counts, so holding never repeats. Each press gets a timestamp. `KEY_STUCK` is reported after 5 s. | T8 |
| **LCD (LM016L, 4-bit)** | Buffered. Only a line whose text changed is rewritten. | — |
| **24C04 I/O** | Writes are split so they never cross a 16-byte page. ACK polling waits out the 5 ms write cycle (at most 10 ms). Any NACK marks the EEPROM as faulty. A 0.5 s idle probe notices a cut SDA even when nothing is being written. Uses `Wire.setWireTimeout` so a broken bus can't hang the MCU. | T7 |
| **Audit ring (20 × 8 B)** | Each record is `seq(2) + time(3) + event(1) + detail(1) + CRC-8(1)`. **No head pointer is stored**: at boot the newest valid sequence number is found. A record torn by a power loss fails its CRC and is skipped. | T5, T6 |
| **Auth block** | Stored twice (copy A and copy B), each with a CRC-8, and written A then B. If one copy is corrupt, the other is used and the bad one is repaired. If both are corrupt, the lock stays in SAFE_FAULT (door locked) instead of falling back to the factory PIN. | T4 |
| **Internal EEPROM fallback** | While the 24C04 is unreachable, `EEPROM_FAULT` and all later events go to an internal AVR EEPROM ring. `DUMP` then prints that log. | T7 |
| **Relay** | Independent hard auto-off after 5.1 s, even if the FSM hangs (invariant I2). Every `door_relay_set(true)` re-arms it. | T1 |
| **Buzzer** | Non-blocking pulse. | — |
| **UART** | 64-byte line buffer. Binary junk and overlong lines are dropped whole. Commands: `DUMP` (non-blocking, one record per 10 ms, oldest first), `STATUS`, and the agent's `ACK` / `ALLOW` / `OTP` / `LOCKOUT`. Sends `LOG` JSON for every new audit event, plus `AUTH_REQ`, `EVENT` and `HB`. | T5, T12 |

24C04 memory map:

| Address | Size | Content |
|---|---|---|
| `0x000` | 3 B | Magic `A5 5A` + layout version `02` |
| `0x004` | 20 B | Auth copy A (`AuthStorage` 19 B + CRC-8) |
| `0x018` | 20 B | Auth copy B |
| `0x030` | 160 B | Audit ring, 20 × 8 B |
| `0x0D0`– | free | Spare |

### Small changes outside my files (and who they affect)

1. **`keypad_pop_key_timed()` added to `interfaces.h`, and the FSM uses it in `IDLE` / `PIN_ENTRY`.** This affects **Burak**, plus the mock and the PC tester. **Why:** the cadence `dt` values used to be measured on the FSM's 20 ms tick. Now they use the driver's debounced press time (5 ms resolution), which gives the agent's biometrics cleaner data. **Ata's** agent gets better `dt` values, and the message format is unchanged.
2. **The FSM's `EMERGENCY` state calls `door_relay_set(true)` every tick.** This affects **Burak**. **Why:** the relay driver's 5 s hard cutoff would otherwise close the door during the 10 s emergency egress window. `UNLOCKED` sets the relay only once, so it is still cut off at 5 s.
3. **`config.h`: `USE_MOCK_DRIVERS` can now be set from the compiler** (`-DUSE_MOCK_DRIVERS=0`). The default is unchanged. **Why:** so the PC driver tests can build the real driver.

### Notes for the team
- **Ilay:** the driver expects exactly the pin table in `README.md` and the 24C04 at address `0x50` (A1/A2 tied to GND). For test T7, put the fault switch in the **SDA** line.
- **Ata:** every audit event is now also sent as `{"type":"LOG","seq":..,"t":..,"evt":"GRANT","det":..,"mem":"EXT"}`. Lines from the agent must end with `\n` and be shorter than 64 characters.
- **Known limit:** timestamps are 24-bit seconds since boot (194 days), and `TIME <epoch>` is not implemented. `DUMP` has no admin PIN, which is a known limitation already listed in the roadmap.

---

## 2026-12-13: Corrections to Student 2's code (made by Ada, Student 3)

**Author:** Ada (Student 3: Peripherals & Interface)

I checked Burak's (Student 2) code against the original assignment (Project 8) and our roadmap, then corrected it. The table below lists every change, whose code is affected and why the change was needed.

**Check:** `tools/pc_fsm_tester/pc_fsm_sim.exe --selftest` runs 30 scripted checks: SHA-256 test vectors, the lockout law, agent online/offline/silent, OTP, emergency exit and EEPROM fault. All 30 pass. The tester was built with MSVC on Windows. I could **not** compile the Arduino `.ino` for the AVR because the Arduino toolchain is not installed on this machine. Burak or Ilay should do **Sketch → Export Compiled Binary** once to confirm it builds.

---

### Summary

| # | Change | Required by the assignment? | Whose code is affected |
|---|---|---|---|
| 1 | The lock works without the AI agent | **Yes** | Burak, Ada, Ata |
| 2 | FNV-1a replaced by salted SHA-256 | **Yes** ("cryptographic PIN hash") | Burak, Ada |
| 3 | Lockout capped at 900 s (was 960 s) | Our spec | Burak |
| 4 | Agent `LOCKOUT` can only lengthen a lockout | Our spec (agent only makes access stricter) | Burak, Ata |
| 5 | A wrong OTP counts as one failed attempt | Our spec | Burak, Ata |
| 6 | 1 s heartbeat added to the superloop | Our spec (needed for #1) | Burak, Ada, Ata |
| 7 | New `EMERGENCY` state (exit button) | Rubric: "emergency stops" (Safety, 15 pts) | Burak, Ata, Ilay |
| 8 | Docs and PC tester updated | Consistency for the report | Burak |
| 9 | New pin map: 4x3 keypad, LCD RS on D11, exit button on D2 | Needed for #7 | Ilay, Ada |

---

### 1. The lock no longer depends on the AI agent

**What changed** (`fsm.cpp`, `interfaces.h`, `config.h`)
- Before: after a correct PIN, the firmware waited 2.5 s for `{"cmd":"GRANT"}`. If no answer came, it **refused entry** ("SENTRY OFFLINE / Fail-Closed").
- Now the firmware tracks whether the agent is online. It counts as online if any line arrived from it in the last 3 s.
  - **Agent offline:** the correct PIN opens the door directly. `AGENT_OFFLINE` is logged when the link drops and `AGENT_ONLINE` when it comes back.
  - **Agent online:** the firmware sends `AUTH_REQ` and gives the agent 1.5 s to object with `OTP` or `LOCKOUT`. If the agent stays silent or drops offline, the PIN alone opens the door.
- `{"cmd":"GRANT"}` was replaced by `{"cmd":"ALLOW"}`, which means "no objection". `{"cmd":"ACK"}` is now only the heartbeat reply and is never treated as a decision.
- Removed `EVT_AGENT_TIMEOUT_DENY` and added `EVT_AGENT_OFFLINE` and `EVT_AGENT_ONLINE`.

**Why:** The assignment makes the agent an **optional +10 bonus**, and says the AVR layer itself "runs the… FSM, and safety interlocks". With the old code, the 100-point base project only worked while the Python script was running. If the script crashed on demo day, nobody could get in. It also broke roadmap test T14 and Gate M2 (kill the agent → lock keeps working). It also goes against our main safety argument (invariant I6): the agent can never open the door, it can only make access stricter.

**Affected**
- **Burak:** FSM logic in `FSM_VERIFY_LOCAL` and `FSM_AGENT_WAIT`.
- **Ada (me):** the UART driver must implement `uart_agent_online()`, treat `ACK` as heartbeat-only, and parse `ALLOW` instead of `GRANT`.
- **Ata:** `sentry_agent.py` must answer every heartbeat with `{"cmd":"ACK"}` and reply `ALLOW` instead of `GRANT`.

### 2. FNV-1a replaced by salted SHA-256

**What changed** (`security_hash.h/.cpp`, `interfaces.h`, `config.h`)
- Wrote a self-contained SHA-256 (FIPS 180-4), with no library to install. The constant table is in flash (`PROGMEM`) on the AVR, and a rolling 16-word schedule keeps stack use to about 64 bytes on the 2 KB ATmega328P.
- PIN digest = `SHA-256(salt[4 bytes] || PIN)`, truncated to the first 16 bytes (`PIN_HASH_LEN`).
- `AuthStorage.pin_hash` changed from `uint32_t` to `uint8_t[16]`, so `sizeof(AuthStorage)` is now 19 bytes instead of 7.
- The constant-time compare now covers all 16 bytes. The candidate hash is wiped after the comparison.

**Why:** The assignment asks for a "**cryptographic** PIN hash comparison". FNV-1a is a fast checksum, not a cryptographic hash, and 32 bits can be brute-forced. SHA-256 is the standard choice and matches our roadmap.

**Affected**
- **Burak:** hashing code.
- **Ada (me):** the EEPROM layout changes because the auth block is now 19 bytes. In the mock driver I moved the ring buffer to `0x20` and changed the magic byte to `0xA9`, so old EEPROM contents get reformatted. My `drivers_hw.cpp` for the 24C04 must store the 19-byte `AuthStorage`.

### 3. Lockout capped at 900 s

**What changed** (`fsm.cpp`, `config.h`): `T_lock(k) = min(30 · 2^(k-1), 900)` s. Added `MAX_LOCKOUT_SEC = 900`.

**Why:** With `MAX_LOCKOUT_TIER = 6`, the old code went up to 960 s. Our spec, the summary and the brute-force math (about 17 days) all assume a 900 s cap.

**Affected:** Burak only.

### 4. Agent `LOCKOUT` can only lengthen a lockout

**What changed** (`fsm.cpp`): lockout duration = `max(formula(tier), sec requested by agent)`, still capped at 900 s. Before, the agent's `sec` simply **replaced** the formula, so `{"cmd":"LOCKOUT","sec":10}` gave a 10 s lockout.

**Why:** Invariant I6: an agent command can only make access stricter.

**Affected:** **Burak.** **Ata** should know that a short `sec` has no effect.

### 5. A wrong OTP counts as one failed attempt

**What changed** (`fsm.cpp`): a wrong or expired OTP now goes to `DENIED` and adds 1 to `fail_count`. The 3rd failure in a row starts the next lockout, exactly like a wrong PIN. Before, **one** wrong OTP immediately raised the tier and locked the keypad. I moved this logic into one shared function, `register_failure()`.

**Why:** Our roadmap says a wrong OTP "counts as a failure". With the old code, a single typo locked out the real user.

**Affected:** **Burak.** **Ata** for the demo: a wrong OTP no longer causes an instant lockout.

### 6. 1 s heartbeat task

**What changed** (`project8_secure_lock.ino`, `interfaces.h`, `config.h`): added Task 6 to the superloop, which sends `{"type":"HB","st":"<STATE>","tier":<k>}` every second. Added `fsm_get_lockout_tier()`.

**Why:** Our spec has a 1 s heartbeat, and #1 needs it: the agent's `ACK` reply to each heartbeat is how the firmware knows it is online.

**Affected**
- **Burak:** superloop.
- **Ada (me):** implement `uart_send_heartbeat()`. It's done in the mock driver.
- **Ata:** reply `{"cmd":"ACK"}` to each `HB`.

### 7. New `EMERGENCY` state (exit button)

**What changed** (`fsm.h/.cpp`, `.ino`, `interfaces.h`)
- New state `FSM_EMERGENCY`. An INT0 exit-button press from any state except BOOT opens the relay for 10 s and logs `EVT_EMERGENCY_EXIT`. Pressing again extends the window.
- **When the window ends, the lockout resumes if one was active.** The exit button can never cancel a lockout (invariant I4).
- Invariant I1 now reads: the relay is on **only in `UNLOCKED` or `EMERGENCY`**.
- New API `safety_exit_init()` / `safety_exit_requested()`. For now it's implemented as a tiny ISR in the `.ino`, next to the watchdog code.
- The FSM now has 11 states.

**Why:** The rubric's Safety category (15 pts) explicitly mentions "emergency stops", and Ata's role covers it. A door lock needs fail-safe egress.

**Affected**
- **Burak:** FSM.
- **Ata:** the ISR and the watchdog belong to his `safety.cpp`. He can move them there unchanged.
- **Ilay:** must wire a pushbutton from D2 to GND.

### 8. Docs and PC tester updated

**What changed**
- `docs/fsm_and_math_model.md`: new state diagram (11 states, no fail-closed), the 900 s cap formula, the SHA-256 section and the safety invariants.
- `tools/pc_fsm_tester/pc_fsm_sim.cpp`: new keys (`A` agent on/off, `Y` ALLOW, `E` exit button) and the new `--selftest` mode.
- `README.md`: pin table and UART protocol.

**Why:** The report and slides are built from these files, so they must match the code.

**Affected:** **Burak:** his docs and tester. **Everyone** reads the README.

### 9. New pin map

**What changed** (`config.h`, `README.md`)

| Signal | Old | New |
|---|---|---|
| Exit button (INT0) | — | **D2** |
| LCD RS | D2 | **D11** |
| Keypad | 4x4, columns D8–D11 | **4x3**, columns **D8–D10** |

**Why:** With a parallel LCD and the I2C EEPROM, all 20 Uno pins were taken, so there was no pin for the emergency button. The PIN only needs `0–9`, `*` and `#`, so the 4th keypad column (A–D) was never used. Dropping it frees a pin. Proteus's `KEYPAD-PHONE` is a 4x3 keypad anyway.

**Affected**
- **Ilay:** wire the schematic to the new table in `README.md`.
- **Ada (me):** the keypad scan now uses 3 columns. It's done in the mock driver, and `drivers_hw.cpp` will use `KEYPAD_COLS`.

---

### Still open (not changed here)
- **Watchdog is 2 s, the spec says 1 s.** This is Ata's code. I left it as is.
- **OTP travels in plain text over UART.** This is allowed by the assignment. If asked in the defense, call it a simulation shortcut.
- ~~**Ada:** write `drivers_hw.cpp` (real 24C04, ring buffer) against the updated `interfaces.h`.~~ Done, see the section above.


---

## 2026-12-17 22:56: Host AI agent, serial line buffering, 1 s WDT/safety module, QA docs & adaptation plots (Ata, Student 4)

**Author:** Ata (Student 4: QA, Safety & AI Agent)

### What changed
- **`ai_agent/sentry_agent.py` & `ai_agent/requirements.txt`:**
  - Implemented the host PC serial bridge (`pyserial>=3.5`, default `CNCB0`, configurable `--port`/`--baud`) connecting Proteus `COMPIM` to `SentryBiometricModel` (`sentry_model.py`).
  - Answers `{"type":"HB",...}` heartbeats with `{"cmd":"ACK"}\n`, evaluates `AUTH_REQ` packets (`ALLOW` / `OTP` / `LOCKOUT`), prints a 4-digit `[PHONE SMS / 2FA OTP CHALLENGE]` box on `OTP`, feeds `EVENT`/`LOG` packets back via `notify_firmware_event()`, forwards console commands (`DUMP`, `STATUS`, `HANG`), saves cadence profiles (`sentry_profile.json`), and logs decisions to `agent_log.csv`.
  - Updated `reader_loop()` to accumulate incoming serial bytes until `\n` before parsing JSON (preventing `timeout=0.1` mid-line splits during slower Proteus simulation ticks) and added `stack_min_free` formatting to `STATUS` output.
- **`ai_agent/plot_agent_log.py`, `ai_agent/agent_log.csv` & `docs/agent_adaptation_plot.png`:**
  - Recorded a clean 13-attempt live Proteus session (`agent_log.csv`: 5 enrollment entries, EMA-adapted `ALLOW` entries, 3 `OTP` challenges, and 1 `LOCKOUT` spike) and added `plot_agent_log.py` to generate the 2-panel 300 DPI figure (`docs/agent_adaptation_plot.png`) for Report Section 6 and Slide 5.
- **`firmware/project8_secure_lock/safety.h`, `safety.cpp` & `project8_secure_lock.ino`:**
  - Moved the Student 4 Watchdog and `INT0` emergency exit ISR placeholders out of `project8_secure_lock.ino` into dedicated `safety.h` / `safety.cpp`.
  - Changed watchdog timeout from `WDTO_2S` to `WDTO_1S`.
  - Added `safety_boot_capture()` at the start of `setup()` to read `MCUSR` (`WDRF`) before clearing it and call `wdt_disable()` prior to `drivers_init()`, added `safety_was_wdt_reset()`, and emitted `{"type":"EVENT","evt":"WDT_RESET","val":1}` on boot when triggered by the watchdog.
- **`docs/threat_model_and_safety.md` & `docs/llm_logbook.md`:**
  - Documented the Threat Model (`TH-1`–`TH-7`), 7 Safety Invariants (`I1`–`I7`), and updated Fault-Injection Test Plan (`T1`–`T14`, removing `T9` and `A2`, aligning `T7` with `I2C_CUT` on `SCL` and `T11` with `HANG`/`WDTO_1S`).
  - Added the initial LLM Engineering Logbook entries (`docs/llm_logbook.md`) covering real prompt → bug → fix cycles.


---

## 2026-12-17 23:05: QA results, LLM Logbook Loop 4 & Student 4 report draft (Ata, Student 4)

**Author:** Ata (Student 4: QA, Safety & AI Agent)

### What changed
- **`docs/threat_model_and_safety.md`:** Updated the `T1–T14` table (`T9` removed) with observed live Proteus results (`T1–T5, T7, T8, T10, T13, T14`), `driver_test.exe` (`T6, T12`), and the `STATUS` stack high-water mark (`stack_min_free = 927 B`); left `T11` marked pending teammate check.
- **`docs/llm_logbook.md`:** Updated Loop 3 verification with the live Proteus `STATUS` stack measurement (`927 B` free / `365 B` peak stack) and added Loop 4 documenting the real Proteus slow-serial `readline()` mid-line JSON split bug and `rx_buf` fix in `sentry_agent.py`.
- **`docs/report_student4_sections.md`:** Added ready-to-assemble report sections (Section 1: Intro & Threat Model, Section 6: Autonomous Sentry & 13-attempt live metrics, Section 7: Safety Invariants & Test Results, Section 8: LLM Logbook summary) for `report.pdf`.
