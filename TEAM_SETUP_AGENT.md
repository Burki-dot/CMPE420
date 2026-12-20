# TEAM_SETUP_AGENT.md: set up and verify Project 8 on a presenter's Windows PC

**Who this file is for:** an AI coding agent (Claude Code, Cursor, etc.) helping one teammate (Ilay, Burak, Ada or Ata). They will present the project live from their own Windows PC.

**Goal:** confirm that, on this PC:
- the Proteus simulation runs;
- the Python Sentry agent connects;
- every demo step behaves as listed below.

**How to report:** after each step, tell the user ✅ or ❌, with the exact output you saw. Every fact in this file was checked against the repo at commit `f48a5a9` on `main`.

---

## 0. Guardrails: read these first, they are not optional

1. **Never save `proteus/project8_secure_lock.pdsprj`.**
   - Don't press Ctrl+S in Proteus, and don't answer "Yes" to "Save changes?".
   - Only Ilay (Student 1) saves the project file.
   - If Proteus asks to save when closing, answer **No**.
   - Clicking switches outside the simulation counts as an edit.
2. **Never commit, push, pull-request, merge, rebase, reset `main`, or rewrite git history.**
   - Read-only git commands (`clone`, `fetch`, `pull`, `status`, `log`) are fine.
   - The repository history was deliberately rewritten, so don't "fix" it.
3. **Do not edit any tracked file:** firmware, hex, agent code or docs. If something seems broken, stop and report it to the user. Don't patch it.
4. **Do not rebuild or replace `proteus/project8_secure_lock.hex`.** The committed hex is the final, tested build (MD5 `63845301F82DFC71190E86AAE780AACD`).
5. **Discard run data before anything is committed.**
   - Running the agent appends rows to the tracked file `ai_agent/agent_log.csv`. That file is the data behind Fig. 9 in the report.
   - Afterwards, run `git restore ai_agent/agent_log.csv`, or use "Discard changes" in GitHub Desktop.
   - `ai_agent/sentry_profile.json` is git-ignored and may stay.
6. **Don't install anything without asking the user first.** That includes Proteus, com0com and Python. Downloads and drivers need their approval.
7. **Report back to the user:** the ✅/❌ table from section 8, plus any error text word for word.

---

## 1. Get the latest repo (fresh clone)

The history of `main` was rewritten on 20 Dec. **A clone made before that must not be pulled or merged. Delete it (or rename it) and clone again.**

```powershell
cd $HOME\Documents
git clone https://github.com/burki-dot/cmpe420.git
cd cmpe420
git log --oneline -3
```
- ✅ The log contains `f48a5a9 Make the agent start on any Windows PC and clarify setup steps`, or a newer commit on top of it.
- ✅ `git status` prints "nothing to commit, working tree clean".
- GitHub Desktop is fine too: File → Clone repository → `burki-dot/cmpe420`.

Check the hex is the final build:
```powershell
Get-FileHash proteus\project8_secure_lock.hex -Algorithm MD5
```
- ✅ The hash is `63845301F82DFC71190E86AAE780AACD`.

---

## 2. Prerequisites (ask the user before installing anything missing)

| Tool | Version | How to check | Notes |
|---|---|---|---|
| **Proteus** | **8.13 or newer** | Proteus → Help → About | The project was saved with 8.13 (`RELEASE="813"` inside the .pdsprj). Older versions may not open it. All parts are standard library parts, so no extra models or libraries are needed. |
| **Python** | **3.9+** | `python --version` (or `py --version`) | Tick "Add python.exe to PATH" when installing. |
| **pyserial** | **≥ 3.5** (`ai_agent/requirements.txt`) | `python -m pip show pyserial` | `run_agent.bat` installs it automatically if it's missing. |
| **com0com** | **signed build 2.2.2.0, x64** | Device Manager → "com0com - serial port emulators" shows **CNCA0** and **CNCB0** | Needed for the agent/bonus only. The installer creates the pair CNCA0 ↔ CNCB0 by default; keep those names. Unsigned builds are blocked on Windows 10/11 with Secure Boot. |
| matplotlib | any | `python -m pip show matplotlib` | Optional, only for `ai_agent/plot_agent_log.py`. |
| Arduino IDE / g++ | — | — | **Not needed** for the demo. |

---

## 3. Offline self-tests (no Proteus needed)

From the repo root:
```powershell
python ai_agent\sentry_model.py --selftest
python ai_agent\sentry_agent.py --selftest
```
- ✅ The last line of the first command is `=== ALL 7 BIOMETRIC MODEL CHECKS PASSED ===`.
- ✅ The last line of the second command is `=== ALL 6 SENTRY AGENT CHECKS PASSED ===`.
- If the second one says `ModuleNotFoundError: sentry_model`, you ran it from the wrong folder. Run it from the repo root exactly as shown.

---

## 4. Open the Proteus project (read-only check)

1. Open `proteus\project8_secure_lock.pdsprj` directly from the cloned folder.
   - Keep the `.pdsprj` and `.hex` in the same folder; the hex is linked by the **relative** path `project8_secure_lock.hex`.
   - If Proteus offers to restore an autosave or backup, answer **No**.
2. Double-click the ATMEGA328P **only to look**, then press **Cancel**. Check:
   - ✅ Program File = `project8_secure_lock.hex`;
   - ✅ Clock Frequency = `16MHz`.
3. Double-click the COMPIM **only to look**, then press **Cancel**. Check:
   - ✅ Physical port `CNCA0`;
   - ✅ 9600 baud, 8 data bits, no parity, 1 stop bit.
4. Find the switch labelled **`I2C_CUT`** (on the SCL line) and check:
   - ✅ it is **closed**.
   - If it is open, close it **only while the simulation is running**, and never save.

---

## 5. Live smoke test

**How to interact:**
- Press keypad keys by **clicking the KEYPAD-PHONE buttons with the mouse** while the simulation runs.
- Type agent commands (`DUMP`, `STATUS`, `HANG`) in the **agent's console window**: click into it first, type the word, press Enter.
- The Virtual Terminal is listen-only.

**Timing:** with all instruments open, Proteus runs at about 1/3–1/7 of real time. A 30 s lockout therefore takes roughly 1.5–3 real minutes. That's normal; don't treat it as a hang.

### 5.1 Start
1. Double-click `run_agent.bat` in the repo root.
   - It prints the Python and pyserial versions, then `=== Agent on CNCB0 (Ctrl+C to stop) ===`.
   - The agent's default port is `\\.\CNCB0` on Windows. A bare `--port CNCB0` is also prefixed automatically.
   - ✅ There is no `[ERROR] Failed to open serial port`.
2. In Proteus press **Play**.
   - ✅ The LCD shows `LOCKED / READY` and `PIN: ____ (#=OK)`.
   - ✅ The Virtual Terminal shows a JSON heartbeat about once per (simulated) second.
   - ✅ Within a few seconds, the agent console shows a line containing **`AGENT_ONLINE`**.

### 5.2 Steps and expected results
| # | Action | Expected result |
|---|---|---|
| 1 | Type `STATUS` in the agent console | `[AVR STATUS] state=IDLE tier=0 agent=1 eeprom=24C04 stack_min_free=…B` |
| 2 | Click `1`,`2`,`3`,`4`,`#` at a steady pace | PIN shows masked (`*`). Agent prints `[SENTRY] Decision=ALLOW … Enrollment n/5` (or `Low risk`). LCD `ACCESS GRANTED` / `Door Open: 5s`; the relay LED lights and the voltmeter reads about +4.41 V for 5 s, then `LOCKED / READY` again. |
| 3 | Repeat step 2 until the agent has 5 enrolment entries | Each one is ALLOW. A fresh PC starts at 0/5; a previous profile in `ai_agent\sentry_profile.json` is reused. |
| 4 | `1234#` with a clearly different rhythm (e.g. all keys about 1 s apart instead of your normal pace) | Usually **OTP**. The agent prints a box `[PHONE SMS / 2FA OTP CHALLENGE] … Enter on keypad: NNNN#`, and the LCD shows `CADENCE ALERT!`. Enter that code plus `#` within 20 s → `ACCESS GRANTED`. If the agent still says ALLOW, type slower. A very large change (e.g. a pause over 2 s) can give `[SENTRY ALERT] Decision=LOCKOUT` instead; that's expected behaviour, not a bug. In the recorded session, gaps of about 1.0–1.3 s gave OTP and a 2.3 s gap gave a 60 s lockout. |
| 5 | Enter a wrong PIN (e.g. `9999#`) | LCD `ACCESS DENIED` / `Attempt 1 of 3` |
| 6 | Enter two more wrong PINs | LCD `LOCKED [Tier 1]` / `Wait: 30s` counting down; keys are ignored; relay off (0.00 V). Wait it out (slow, see Timing). |
| 7 | While running, **open `I2C_CUT`** | LCD `FAULT: I2C/MEM` / `FAIL-SAFE LOCKED`, relay off; agent shows `HW_FAULT_I2C` / `EEPROM_FAULT` |
| 8 | **Close `I2C_CUT`** again | Within about 1 s (simulated) the agent shows `HW_RECOVERED` / `EEPROM_RECOVERED`; the MCU re-runs BOOT and the LCD returns to `LOCKED / READY` (or back to the lockout countdown if a lockout was active; this is intended, since it can't be shortened). |
| 9 | Type `DUMP` in the agent console | `[AVR] --- AUDIT LOG DUMP (24C04) oldest first ---`, then lines `#1 seq=…`, then `--- END DUMP (N records) ---` (at most 20 records) |
| 10 | Type `HANG` in the agent console | Agent shows `evt=HANG`. About 1 s of simulated time later, the Proteus **Simulation Log** shows `[AVR WATCHDOG] Timer expired`, the MCU reboots (agent prints `[AVR BOOT] …`) and the LCD returns to `LOCKED / READY`. A following `DUMP` contains `WDT_RESET`. |
| 11 | Press **Ctrl+C** in the agent window | Agent prints `[AGENT OFFLINE] …`. Within 3 s the AVR logs `AGENT_OFFLINE` (visible on the Virtual Terminal), and `1234#` still unlocks on the base rules. |

After the test: stop the simulation, close Proteus **without saving**, then run `git restore ai_agent/agent_log.csv` and `git status` → ✅ clean.

---

## 6. Demo-day tips (tell the user)

- **Enrol on the presenting PC before the talk.** Do 5 normal `1234#` entries with the agent running. The profile is saved in `ai_agent\sentry_profile.json` and loads automatically next time, so the OTP demo works live.
  - To start over, run `python ai_agent\sentry_agent.py --reset-profile`, or type `/reset` in the agent console.
- **Time of day matters.** Between 20:00 and 07:00 the agent adds +1.0 to the risk score (off-hours). Recent wrong PINs add +0.5 each. Thresholds:
  - R < 2.0 → ALLOW
  - 2.0 ≤ R < 4.0 → OTP
  - R ≥ 4.0 → LOCKOUT
  - Any key gap under 45 ms is treated as a bot → LOCKOUT.
  - So in an evening rehearsal, OTP appears more easily than in a daytime presentation.
- **Do the lockout demo last** (or skip waiting). The 30 s lockout takes minutes of real time in Proteus.
- **Before presenting:**
  - `I2C_CUT` is closed;
  - the agent shows `AGENT_ONLINE`;
  - the working tree is clean (`agent_log.csv` changes discarded).
- **Click into the agent console** before typing `DUMP` / `STATUS` / `HANG`.
- The factory PIN is `1234`. The OTP is 4 digits plus `#`, and you have 20 s to enter it.

---

## 7. Troubleshooting

| Symptom | Likely cause → fix |
|---|---|
| Proteus can't open the .pdsprj | Proteus older than 8.13 → the user must update Proteus. |
| MCU error "program file not found" | The .pdsprj was copied without the hex → open it from the cloned `proteus\` folder. |
| LCD shows nothing or garbage; UART text garbled | The MCU clock is not 16 MHz → check step 4.2. Don't save a change; report it. |
| LCD shows `FAULT: I2C/MEM` right after Play | `I2C_CUT` is open → close it while the simulation runs. |
| Agent: `[ERROR] Failed to open serial port '\\.\CNCB0'` | com0com is missing or the pair isn't named CNCA0/CNCB0. Or another program (a second agent, a terminal app) already has CNCB0 open → close it and retry. |
| COMPIM error at Play / no `AGENT_ONLINE` | Proteus can't open CNCA0 (com0com not installed, or another program has it). Check Device Manager for CNCA0/CNCB0. |
| `python` not found | Use `py` instead, or reinstall Python with "Add to PATH". The `.bat` calls `python`. |
| `pip install` fails | No internet or proxy → install pyserial manually: `python -m pip install "pyserial>=3.5"`. |
| Always OTP, even with normal typing | Off-hours (+1.0) plus recent wrong PINs (+0.5 each), or an old profile → do a correct entry first (it clears the failures), or `--reset-profile` and enrol again. |
| Simulation looks frozen during a lockout | It's just slow (see Timing). STATUS still answers. |
| `git status` shows `agent_log.csv` modified | Expected after a run → `git restore ai_agent/agent_log.csv`. |

---

## 8. Report template (send this to the user)

```
Repo: commit ______ (contains f48a5a9: yes/no) | hex MD5 OK: yes/no
Proteus version: ____ | Python: ____ | pyserial: ____ | com0com CNCA0/CNCB0: yes/no
Self-tests: model 7/7 __ | agent 6/6 __
Live: AGENT_ONLINE __ | STATUS __ | 1234# grant __ | enrolment 5/5 __ | OTP __ | wrong PIN __ | Tier 1 lockout __
      I2C fault __ | recovery __ | DUMP __ | HANG/WDT reset __ | agent offline + base rules __
Working tree clean after run: yes/no | .pdsprj NOT saved: confirmed
Problems (exact text):
```
