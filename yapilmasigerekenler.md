# Yapılması Gerekenler (Team To-Do List) — Project 8

_Last updated: 16 Dec 2026_

## Student 1 (Hardware & Simulation)
1. Review and merge [PR 2](https://github.com/Burki-dot/CMPE420/pull/2) for the Proteus project, hex and README, and [PR 1](https://github.com/burki-dot/cmpe420/pull/1) for the team task list.
2. Take F7 and F8 by hand with Win+Shift+S, holding each button for about a second. Close I2C_CUT again after F8.
3. Take F3: delete the diode, take the shot, then undo with Ctrl+Z and save.
4. The RAM bug is fixed (17 Dec) and the new hex is in `proteus/`. Take F2 (the unlock pulse on the scope) and F6 (the EEPROM write).
5. Once Ata's agent works, take F9 (the agent talking to Proteus).
6. Write report sections 2 and 3, and explain why the cut switch moved to SCL. Make slides 1 and 2, and prepare your 70-second talk and defense answers.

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
3. ✅ Rebuilt the hex and put it in `proteus/`. Still to do: tell Student 1 so they can retest.
4. ✅ (Ada, 17 Dec) Added a stack measurement: `STATUS` now reports `stack_min_free`, the least free RAM since reset. **Ilay:** after F2 and F6, also run a wrong PIN, a lockout and `DUMP`, then type `STATUS` and take a screenshot. It proves the RAM fix holds.
5. ✅ (Ada, 17 Dec) Added the `HANG` debug command (`DEBUG_HANG_CMD 1`, on in the demo hex) and the `WDT_RESET` audit event, for T11. **Ilay:** type `HANG`; about 1 s later the board resets; then type `DUMP` and take a screenshot of `WDT_RESET` in the log.

## Ata (agent and testing)
1. Add `sentry_agent.py`, which the bonus needs. It talks to the board over the serial port at 9600 and can send DUMP and STATUS commands.
2. Change the watchdog from 2 s to the 1 s the spec asks for, and log watchdog resets.
3. Remove test T9 (the reed switch) from the test plan.
4. Test the agent on your PC through the CNCB0 port.

## Burak (timing)
- Remove the A2 scope trace from the timing plan, and use the relay trace instead.
