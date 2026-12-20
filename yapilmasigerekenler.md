# Yapılması Gerekenler (Team To-Do List) — Project 8

_Last updated: 18 Dec 2026 (late, Ada)_

## 📣 Notices from Ada (18 Dec): please read your line
- **Ilay:** I ran the Proteus project on my PC for T11 and the screenshots. **Nothing in `project8_secure_lock.pdsprj` changed**: I added an I2C debugger only temporarily, undid it and never saved. If Proteus asks to save or to restore an autosave, answer **No**. `I2C_CUT` is closed. I also fixed one line in `proteus/README.md`: it said an I2C Debugger is on SDA/SCL, but the saved schematic has none. My I2C debugger capture can be your **F6** (EEPROM write) if you want it. Details in `CHANGES.md`.
- **Ata:** **T11 passed on my PC** (watchdog reset at 5.67 s, `WDT_RESET` in `DUMP`). Your two docs still say "Bekliyor": `docs/threat_model_and_safety.md` and `docs/report_student4_sections.md`. I'm sending you `for_Ata_T11.md`, the T11 screenshots, my report section 5 and the I2C figure. Please still review the `safety.cpp` change (`PROTEUS_WDT_DEMO`).
- **Burak:** FYI only, no change to your code. (1) `config.h` has the new `PROTEUS_WDT_DEMO` flag, and the PC testers got a one-line stub. (2) Seen in Proteus: the 3rd wrong PIN goes straight to the lockout screen; after an I2C fault during a lockout, the countdown restarts at the full 30 s (safe, never shorter). Good to know for your defense.
- **Everyone:** `drivers_hw.cpp` got a cleanup (comments + named constants). The rebuilt hex is **byte-identical** to the one in `proteus/`, so nothing needs retesting.

## Student 1 (Hardware & Simulation)
1. ✅ PR 1 and PR 2 merged (17 Dec).
2. ✅ (20 Dec) Report sections 2 and 3 are in `docs/report_student1_sections.md`, including why the cut switch is on SCL.
3. ✅ (20 Dec) Slides 1 and 2 are in `docs/slides_1_2_student1.pptx` / `.pdf`. The 70-second talk and defense answers are in `docs/slides12_and_defense_student1.md`.
4. ✅ (20 Dec) `proteus/README.md` cleaned up: the old checklist was wrong (VT on TX only, cut switch on SCL, COMPIM on CNCA0), and the saved schematic **does** have an I2C debugger (far left, net labels).
5. ✅ Figures F1, F2a/F2b, F4/F4b, F5, F7 (T11 DUMP) and F9 are in `docs/figures/student1/`.
6. ✅ (20 Dec) F3 taken on a copy of the design with 100 mH added to the relay coil (Proteus's relay has no inductance). The submitted `.pdsprj` is unchanged. Files in `docs/figures/student1/F3_*.jpg`.
7. **Still to do:** get F6 (I2C debugger page write) from Ada, who captured it on 18 Dec. ✅ F8 (`FAULT: I2C/MEM`) captured on 20 Dec.

## Ada and Burak (firmware)
1. ✅ **Done (17 Dec): RAM 87% → 42% → 36%.**
   - **Step 1 (87% → 42%, 1789 → 877 B):** all fixed text (LCD lines, state/event names, JSON keywords, `snprintf` formats) moved from RAM to flash with `FS("...")`.
   - **Step 2 (42% → 36%, 877 → 755 B):**
     - Removed the FSM's duplicate denial-text buffers (−34 B).
     - Stopped GCC's switch tables in RAM with `NO_SWITCH_TABLE` (−50 B).
     - Moved the keypad tables to flash (−19 B).
     - Shrank the key FIFO from 8 to 4 slots (−20 B).
   - Details in `CHANGES.md`.
   ~~**Fix the RAM bug. This is urgent.** RAM is at 87%, and the board crashes after any PIN check. Move fixed text into flash with `F("...")`, put the hash constants in `PROGMEM`, and shrink the log and serial buffers. Aim for about 70% RAM.~~
2. ✅ Set `USE_MOCK_DRIVERS` to 0 in `config.h`.
3. ✅ Rebuilt the hex and put it in `proteus/`. ✅ (18 Dec) Latest hex is the `PROTEUS_WDT_DEMO` build; Ilay told via the notices above.
4. ✅ (Ada, 17 Dec) Added a stack measurement: `STATUS` now reports `stack_min_free`, the least free RAM since reset. **Ilay:** after F2 and F6, also run a wrong PIN, a lockout and `DUMP`, then type `STATUS` and take a screenshot. It proves the RAM fix holds.
5. ✅ (Ada, 17 Dec) Added the `HANG` debug command (`DEBUG_HANG_CMD 1`, on in the demo hex) and the `WDT_RESET` audit event, for T11. ✅ (Ada, 18 Dec) **Done in Proteus by Ada** after the `PROTEUS_WDT_DEMO` fix: reset happens, `WDT_RESET` is in `DUMP`. Ilay doesn't need to do this one.
6. ✅ (Ada, 18 Dec) Light cleanup of `drivers_hw.cpp`: fixed two "cut SDA" comments (it's SCL), named 10 bare numbers. Hex byte-identical, no retest.
7. ✅ (Ada, 18 Dec) Evidence: 7 LCD screens, I2C debugger page-write capture, T11 screenshots. Report section 5 and slide 4 are ready (Ada sends them).

## Ata (agent and testing)
1. Add `sentry_agent.py`, which the bonus needs. It talks to the board over the serial port at 9600 and can send DUMP and STATUS commands.
2. Change the watchdog from 2 s to the 1 s the spec asks for, and log watchdog resets.
3. Remove test T9 (the reed switch) from the test plan.
4. Test the agent on your PC through the CNCB0 port.
5. **New (18 Dec, from Ada): run T11 on your PC with the new hex.** _(Update: it already passed on Ada's PC. This step only checks it also works on yours; the doc updates are needed either way.)_
   - Why: Proteus has a known bug that switches the AVR watchdog off on its first kick, so `HANG` never reset the board. The new hex has `PROTEUS_WDT_DEMO 1`: the watchdog is armed only by `HANG`. Details in the "`PROTEUS_WDT_DEMO` flag" entry of `CHANGES.md`. Please also review the `safety.cpp` change (your module).
   - **Before you start: save your own work** (commit it, or `git stash push -m "Ata work before T11"`) until `git status` is clean. The discard step below can't be undone.
   - Steps:
     1. Pull, open `proteus/project8_secure_lock.pdsprj`, press Play, then start the agent (`--port CNCB0`; if it can't open the port, use `--port \\.\CNCB0`).
     2. Wait for `AGENT_ONLINE`, then type `HANG`. Within about 1 s of **simulated** time (status bar), the Virtual Terminal should show a new `BOOT`, then `{"type":"EVENT","evt":"WDT_RESET","val":1}`.
     3. Type `DUMP`: the newest records should end with `BOOT`, then `WDT_RESET`. Screenshot it.
     4. Check the Simulation Log has no "Watchdog timer setup sequence timed out" warnings.
   - If it passes on your PC: mark T11 as passed in `docs/threat_model_and_safety.md` and `docs/report_student4_sections.md`, add the screenshot to Döngü 2 in `docs/llm_logbook.md`, and note the Proteus watchdog bug and the demo flag there.
   - If it fails the same way Ada's first runs did (no reset, or "Watchdog timer setup sequence timed out"): first check you pulled and Proteus loaded the new hex ("Read total of 21864 bytes" in the Simulation Log). If it still fails, **don't redo the debugging: stop, discard only the edits you made while trying (`git restore firmware/ proteus/`, never `git restore .`; nothing committed or pushed; `git stash pop` if you stashed), delete this step, and tell Ada.** Her T11 run and screenshots already prove the test (she'll send them with `for_Ata_T11.md`). Still do the review and the doc updates.

## Burak (timing & report)
- ✅ **Done (18 Dec, Burak):** Removed the A2 scope trace from the timing plan and replaced it with the relay scope trace (`PB4` + `COIL_LOW`) and Logic Analyzer (`SDA/SCL` + `MCU_TX`). Added ready-to-assemble Report Section 4 + Section 6 math parameter table (`docs/report_student2_sections.md`), vector TEFSM diagram (`docs/tefsm_11states_diagram.svg` + updated `docs/project8_tefsm_11states.drawio`), and finalized Slide 3 & defense notes (`docs/slide3_and_defense_student2.md`). No firmware or Proteus files touched.
