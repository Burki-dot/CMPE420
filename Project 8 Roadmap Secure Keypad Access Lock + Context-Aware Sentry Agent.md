# Project 8 Roadmap: Secure Keypad Access Lock + Context-Aware Sentry Agent

Dec 4, 2026 · @knk

## Overview

We build a PIN-protected door controller on an ATmega328P in Proteus, then add a Python "Context-Aware Sentry" agent for the +10 bonus. Code freeze is Dec 18, and the zip goes in on Dec 20. That is the safe target, because our slot could be Dec 21, 23 or 25.

**What the base project must do (100 pts):**

- Read a 4x4 matrix keypad and show masked PIN entry (`****`) on a 16x2 LCD (LM016L).
- Hash the entered PIN (salted SHA-256) and compare it with the hash stored in EEPROM. The plaintext PIN is never stored or sent.
- Correct PIN: energise the 5V relay (door strike) for 5 s, then relock automatically.
- After 3 wrong PINs, lock the keypad for 30 s. Every further lockout doubles: 30 → 60 → 120 → 240 → 480 s, capped at 900 s.
- Log every security event (grant, deny, lockout, boot, fault, and so on) with a timestamp to a 20-entry ring buffer in I2C EEPROM (24C04).
- Answer a `DUMP` command on the UART (Virtual Terminal) by printing the 20 log entries, oldest first.
- Run as a non-blocking, time-triggered superloop with no `delay()`, driven by a formal FSM, with the hardware watchdog enabled.

**What the bonus adds (+10 pts):** the AVR streams JSON telemetry through COMPIM to a Python agent on the PC. For each PIN entry it sends the timing between keystrokes, never the digits. The agent learns each user's typing rhythm (keystroke biometrics). When the PIN is right but the rhythm is wrong, it orders an OTP challenge. It also raises the lockout level when it sees an attack pattern, and it adapts the profile after every genuine entry. That gives us the Sense → Reason → Act → Adapt loop the brief asks for.

**How we are graded:** FSM and math, 20 · Proteus schematic and instruments, 25 · code architecture, 25 · safety and edge cases, 15 · 5-minute presentation and defense, 15 · agent bonus, +10. Each section below links its work to one of these rubric lines.

## Interface contract: pins, memory map, protocol

All four of us agree this section on day 1 and freeze it. That lets everyone work in parallel without breaking each other's code. Any change after that needs a message to the whole group.

### Pin map (ATmega328P / Arduino Uno, 16 MHz)

A parallel LCD, an 8-wire keypad, UART and I2C use all 20 Uno pins. So the LCD goes on the I2C bus through a PCF8574 expander, which frees 6 pins for the LEDs, the door sensor and the exit button.

| Pin | Connected to | Notes |
| --- | --- | --- |
| D0 / D1 | UART RX / TX → COMPIM + Virtual Terminal | 9600 baud, 8N1 |
| D2 (INT0) | Request-to-exit / emergency button | Falling-edge interrupt, pull-up |
| D3 | Buzzer | Non-blocking beep patterns |
| D4–D7 | Keypad rows R1–R4 | Driven low one at a time |
| D8–D11 | Keypad columns C1–C4 | INPUT\_PULLUP |
| D12 | Relay driver (BC547 + 1N4007 flyback) | HIGH = door unlocked |
| D13 | Green LED | Unlocked |
| A0 | Red LED | Locked / lockout blink |
| A1 | Door reed switch | Detects a forced door |
| A2 | Debug / timing pin | Toggled around the hash, for the scope |
| A4 / A5 | I2C SDA / SCL, 4.7 kΩ pull-ups | 24C04 @ 0x50–0x51, PCF8574 LCD @ 0x20, optional DS1307 RTC @ 0x68 |
| RESET | Pushbutton to GND | Simulates a power loss during the demo |

Fallback: if the PCF8574 LCD is unreliable in your Proteus version, use a parallel LCD and drop the LEDs and the reed switch.

### EEPROM memory map (24C04 = 512 bytes)

| Address | Size | Content |
| --- | --- | --- |
| 0x000 | 3 B | Magic `0xA5 0x5A` + layout version |
| 0x003 | 4 × 21 B | 4 user slots: user id (1) + salt (4) + truncated SHA-256 hash (16). Slot 0 = admin |
| 0x057 | 4 B | Persistent security state: fail\_count, lockout\_level, CRC-8 (so a reboot does not reset a lockout) |
| 0x080 | 20 × 8 B | Audit ring buffer: seq (2) + timestamp (4) + event code (1) + user id · CRC (1) |
| 0x120– | free | Spare / future cadence profile |

The ring has no separate head pointer. At boot, the firmware scans the 20 entries and takes the one with the highest valid sequence number as the newest. This gives three things: wear levelling, safe recovery from a power loss in the middle of a write, and nothing that can be deleted (the "immutable" log). The 24C04 has 16-byte pages and a 5 ms write cycle. Each write uses ACK polling and never crosses a page boundary.

**Event codes:** BOOT, WDT\_RESET, GRANT, DENY, LOCKOUT\_START, LOCKOUT\_END, DOOR\_FORCED, EMERGENCY\_EXIT, PIN\_CHANGED, EEPROM\_FAULT, AGENT\_OFFLINE, OTP\_CHALLENGE, OTP\_PASS, OTP\_FAIL.

**Timestamp:** seconds since boot from `millis()`. On connect, the agent sends `TIME <epoch>` and the firmware adds that offset. If we have time, a DS1307 RTC on the same I2C bus replaces this.

### UART protocol (9600 baud, one line per message, `\n`-terminated)

| Direction | Message | Meaning |
| --- | --- | --- |
| PC → AVR | `DUMP` | Print the 20 log entries, oldest first, one line each |
| PC → AVR | `STATUS` | Print state, fail\_count, lockout level |
| PC → AVR | `TIME 1765000000` | Set the clock offset |
| AVR → PC | `{"ev":"HB","st":"IDLE","lvl":0}` | Heartbeat, every 1 s |
| AVR → PC | `{"ev":"AUTH","u":1,"ok":1,"dt":[312,280,295],"fails":0,"hr":14}` | One PIN attempt: inter-key ms only, never the digits |
| AVR → PC | `{"ev":"LOG",...}` | A copy of each new audit event |
| PC → AVR | `{"cmd":"ACK"}` | Heartbeat reply, so the AVR knows the agent is alive |
| PC → AVR | `{"cmd":"OTP","h":"<hex>"}` | Hold the door and ask for an OTP whose salted hash is `h` |
| PC → AVR | `{"cmd":"LOCKLVL","val":3}` | Raise the lockout level. The firmware ignores any value below its own |

In a real product, `DUMP` would need the admin PIN. We mention this in the defense as a known limitation, or we implement `DUMP <adminPIN>` if time allows.

## FSM design and math models (rubric: 20 pts)

The controller is an Extended FSM with timed guards, which is a timed automaton. Outputs follow the Moore style: the relay and LEDs depend only on the current state, which makes the safety invariants easy to prove. The extended variables are `fail_count`, `lockout_level`, `pin_buf[]`, `pin_len`, `t_state` (when the current state was entered), `agent_online` and `otp_hash`.

&#91;embedded content: access-lock FSM · 10 states, timed guards\]

Only UNLOCKED and EMERGENCY drive the relay. Each exit from VERIFY ends on a timer, so the controller can never get stuck outside IDLE. Student 2 redraws this in draw.io for the report.

### State transition table

| From | Event / guard | To | Action |
| --- | --- | --- | --- |
| BOOT | EEPROM magic + CRC valid | IDLE, or LOCKOUT if a saved lockout was active | Load slots, rebuild the ring head, log BOOT or WDT\_RESET |
| BOOT | I2C NACK or bad CRC | ALARM (EEPROM\_FAULT) | Fall back to internal EEPROM, log fault |
| IDLE | Digit key | ENTRY | Start pin\_buf, record the key time |
| ENTRY | Digit \[pin\_len < 8\] | ENTRY | Append, show `*`, store the inter-key interval |
| ENTRY | `*` | IDLE | Clear the buffer |
| ENTRY | `#` \[pin\_len ≥ 4\] | VERIFY | — |
| ENTRY | \[now − t\_last\_key ≥ 10 s\] | IDLE | Timeout, clear |
| VERIFY | hash matches \[cadence OK or agent offline\] | UNLOCKED | fail\_count = 0, lockout\_level = 0, log GRANT |
| VERIFY | hash matches, agent sends OTP cmd | OTP\_WAIT | Log OTP\_CHALLENGE |
| VERIFY | no match \[fail\_count + 1 < 3\] | DENIED | fail\_count++, log DENY |
| VERIFY | no match \[fail\_count + 1 = 3\] | LOCKOUT | lockout\_level++, persist, log LOCKOUT\_START |
| DENIED | \[now − t\_state ≥ 1.5 s\] | IDLE | — |
| LOCKOUT | \[now − t\_state ≥ T\_lock(level)\] | IDLE | fail\_count = 0, log LOCKOUT\_END |
| UNLOCKED | \[now − t\_state ≥ 5 s\] | IDLE | Relay off |
| OTP\_WAIT | correct OTP within 60 s | UNLOCKED | Log OTP\_PASS |
| OTP\_WAIT | wrong OTP, or 60 s pass | DENIED | Log OTP\_FAIL, counts as a failure |
| any locked state | reed switch opens | ALARM | Siren, log DOOR\_FORCED |
| any state | INT0 exit button | EMERGENCY | Relay on (fail-safe egress), log EMERGENCY\_EXIT |
| ALARM / EMERGENCY | admin PIN entered | IDLE | Log the clear |

Keys are ignored in LOCKOUT, and the LCD shows a live countdown. Because every wait is a timestamp comparison, the LCD, buzzer, UART and watchdog keep running during a lockout.

### Math and timing models for the report

**1. Exponential back-off.** k is the lockout count since the last success:

```latex
T_{lock}(k) = \min\left(30 \cdot 2^{\,k-1},\ 900\right)\ \text{s}
```

**2. Brute-force resistance.** The threat model is an attacker at the keypad. A 4-digit PIN gives N = 10^4, so a random search needs N/2 = 5,000 guesses on average. With no lockout, at about 3 s per try, that takes about 4.2 hours. With our lockout, 5,000 / 3 ≈ 1,667 lockouts. Almost all of them hit the 900 s cap, so the total is about 1.5 × 10^6 s ≈ 17 days. A 6-digit PIN multiplies this by 100, to about 4.7 years.

```latex
T_{attack} \approx \frac{N}{2 \cdot 3} \cdot T_{cap} = \frac{10^4}{6} \cdot 900\,\text{s} \approx 1.5 \times 10^{6}\,\text{s}
```

**3. Door-strike actuator (the physical plant).** The relay coil is an RL circuit. When the transistor switches off, the diode clamps the inductive spike (v = L di/dt), which we show on the scope with and without the diode.

```latex
L\frac{di}{dt} + R\,i = V_{cc} \;\Rightarrow\; i(t) = \frac{V_{cc}}{R}\left(1 - e^{-t/\tau}\right),\quad \tau = \frac{L}{R}
```

**4. EEPROM endurance.** The ring spreads writes over 20 slots. E is the rated write cycles (100k for the internal AVR EEPROM, 1M for the 24C04) and e is events per day. At 200 events a day, the internal EEPROM lasts about 27 years and the 24C04 about 270 years.

```latex
\text{Lifetime}_{days} = \frac{E \cdot 20}{e}
```

**5. Timing budget for the superloop.** Measure each item with the A2 debug pin on the scope or logic analyzer, and put the real numbers in the report.

| Task | Period / deadline | Notes |
| --- | --- | --- |
| Keypad scan | every 10 ms | A key counts once it is stable for 2 scans (20 ms debounce) |
| FSM step | every 10 ms | Reacts to a key or timer within 10 ms |
| Hash + compare | once per `#` | Measure it; it must stay well below the 1 s watchdog |
| LCD refresh | every 200 ms | Rewrite only changed lines; I2C writes are slow |
| Heartbeat JSON | every 1 s | Agent is marked offline after 3 s with no ACK |
| Watchdog | 1 s timeout | `wdt_reset()` once per loop pass |
| Relay hold | 5 s ± 10 ms | Confirm on the scope |

`millis()` overflows after 49.7 days. Always write `now - t_start >= period` with unsigned math, which stays correct across the overflow. This is a likely defense question.

## Bonus: Context-Aware Sentry agent (+10)

The agent can make access stricter, but it can never open the door by itself. The AVR stays the only authority over the relay. This one rule is our main safety argument for the bonus, so all four of us should be able to say it.

To earn the full bonus, the brief asks for three things: a seamless two-way Proteus link, autonomous reasoning, and real-time adaptation. Here is how each step of the agent loop works.

### Sense

- The firmware sends one `AUTH` JSON per PIN attempt: user id, result, the inter-key intervals in ms (`dt`), recent fails and the hour of day.
- It also sends a heartbeat every 1 s and a copy of every log event.

### Reason

The agent keeps a model for each user. During enrollment (the first 10 genuine entries), it records the mean μᵢ and standard deviation σᵢ of each inter-key interval.

For a new attempt, it computes a cadence anomaly score:

```latex
s = \frac{1}{n}\sum_{i=1}^{n} \frac{|dt_i - \mu_i|}{\sigma_i}
```

Then it combines the score with context into a risk value. Starting weights: w₁ = 1, w₂ = 0.5 per recent fail, w₃ = 1 outside 07:00–20:00. Tune them on our own data.

```latex
R = w_1 s + w_2 \cdot \text{recent\_fails} + w_3 \cdot \text{off\_hours}
```

| Risk | Decision | Command sent |
| --- | --- | --- |
| R < 2 | Normal: let the firmware grant | `ACK` |
| 2 ≤ R < 4 | Suspicious: correct PIN, wrong rhythm | `OTP` challenge |
| R ≥ 4, or a guessing pattern (many fails, or sequences like 1234, 1235, …) | Attack | `LOCKLVL` raised, plus an alert in the console |

### Act

- **OTP challenge:** the agent makes a random 6-digit code with Python's `secrets` module. It prints the code in a "phone" window, which stands in for an SMS. It sends the AVR only the salted hash, so the code never travels in plain text. The user types the OTP on the keypad, and the AVR hashes and compares it itself. The code expires after 60 s.
- **Adaptive lockout:** a `LOCKLVL` command makes the next lockout longer. The firmware clamps it, so the agent can only raise the level.

### Adapt

- After each accepted entry, the agent updates μ and σ with an exponential moving average (α = 0.1). The profile follows the user's habit as it changes. It never learns from a failed or OTP-failed attempt.
- The agent writes every decision to `agent_log.csv`. Plots from that file of cadence and risk scores go in the report and slides.

### Graceful degradation

If no `ACK` arrives for 3 s, the firmware sets `agent_online = 0` and logs AGENT\_OFFLINE. It then keeps working under the base PIN and lockout rules alone. We demo this by stopping the Python script during the presentation.

### Optional LLM layer (only if time allows)

The agent can pass the audit log to an LLM (Ollama locally, or the Gemini API) to answer questions like "who entered after 18:00 today?", or to write a one-paragraph incident summary after a lockout. Keep it outside the decision path, because an LLM must never decide whether the door opens.

### Proteus COMPIM setup

1. Install a virtual COM pair (com0com, or a paid tool such as VSPE) linking COM1 and COM2.
2. Place COMPIM in Proteus, set its physical port to COM1, and set both physical and virtual baud to 9600, 8N1.
3. Wire COMPIM to the MCU's RX and TX. COMPIM's pin labels are confusing, so if nothing arrives, swap TX and RX.
4. Connect the Virtual Terminal's RXD to the MCU's TX line, so it only listens. Commands like `DUMP` then come from the Python console.
5. In Python, open COM2 with `serial.Serial('COM2', 9600, timeout=0.1)`. Run a reader thread and a decision loop so the agent never blocks.

## Roles and responsibilities

Each member owns one subsystem and also owns one part of the bonus, so every person can defend part of the agent. Write your names into the headings below.

### Student 1: Hardware and Simulation Architect — \_\_\_\_

Main rubric line: Proteus schematic and simulation (25 pts).

- Build the full schematic in Proteus to the pin map: ATmega328P with a 16 MHz clock set in its properties (a wrong clock garbles the baud rate), 4x4 KEYPAD-PHONE, PCF8574 + LM016L, 24C04 with 4.7 kΩ I2C pull-ups, relay driven by a BC547 with a 1N4007 flyback diode, buzzer, LEDs, reed switch, exit button, RESET button.
- Lay it out cleanly with labelled nets and wire terminals instead of crossing wires, grouped by block: MCU, input, I2C bus, power stage, comms.
- Add the virtual instruments:
  - Oscilloscope on the relay coil and the A2 debug pin.
  - Logic analyzer on the keypad rows, SDA and SCL.
  - I2C debugger on the bus, to show EEPROM writes and ACKs.
  - Virtual Terminal on TX.
  - DC voltmeter on the relay coil.
- Add fault-injection switches: one that cuts SDA (EEPROM disconnect) and one that opens the reed switch (forced door).
- Capture the screenshots and scope plots for the report.
- Load the compiled `.hex` (Arduino IDE: Sketch → Export Compiled Binary) and keep the `.pdsprj` runnable.
- **Bonus part:** set up com0com and COMPIM, and make sure the two-way link works on the presentation laptop.

### Student 2: Core Algorithm and FSM Engineer — \_\_\_\_

Main rubric line: theoretical modeling and FSM design (20 pts), and part of code architecture.

- Draw the formal state diagram (draw.io) from the transition table, with guards, actions and timed transitions marked.
- Write `fsm.cpp` and `fsm.h`: the state enum, a `switch`-based step function, and an entry action for each state.
- Write `scheduler`: the non-blocking time-triggered superloop (10 ms, 200 ms and 1 s tasks), with `wdt_reset()` once per pass.
- Write `auth.cpp`: salted SHA-256 with a small library such as rweather's Crypto, a constant-time compare (no early-exit `memcmp`), the exponential lockout and persistent fail state.
- Write the math section of the report: back-off formula, brute-force analysis, RL relay model, EEPROM lifetime, timing budget.
- **Bonus part:** design the agent's reasoning: the cadence score, the risk formula, the thresholds and the EMA adaptation. Write `sentry_model.py` together with Student 4.

### Student 3: Peripherals and Interface Specialist — \_\_\_\_

Main rubric line: embedded code architecture (25 pts), drivers and UI.

- Write `keypad_drv`: non-blocking scan every 10 ms, 2-sample debounce, key events with timestamps (the timestamps feed the cadence data), stuck-key detection after 5 s.
- Write `eeprom_log`: an I2C 24C04 driver with page-safe writes, ACK polling and NACK detection, plus the ring buffer (seq numbers, CRC-8, head rebuilt at boot), the user slots and the internal-EEPROM fallback.
- Write `lcd_ui`: screens for Enter PIN, masked entry, Access Granted, Denied (n of 3), LOCKED with countdown, OTP prompt, ALARM and LOG FAULT. Refresh only changed lines.
- Write `actuators`: relay control with a hard 5 s auto-off, and non-blocking buzzer patterns (short beep per key, long beep on deny, siren on alarm).
- Write `uart_proto`: a line parser with a bounded buffer, the `DUMP`, `STATUS` and `TIME` commands, and JSON output.
- **Bonus part:** the firmware side of the link: `AUTH` and heartbeat messages, parsing `ACK`, `OTP` and `LOCKLVL`, and the OTP\_WAIT entry screen.

### Student 4: QA, Safety and LLM Lead — \_\_\_\_

Main rubric line: safety, supervisory guards and edge cases (15 pts), plus the report and LLM logbook.

- Write the threat model: brute force, shoulder-surfing, power-cycling to reset a lockout, a forced door, EEPROM tampering or disconnection, UART snooping.
- Write the safety invariants (in the QA section) and check that the code enforces each one.
- Write `safety.cpp`: watchdog setup, reading the reset cause from MCUSR at boot (to log WDT\_RESET), the INT0 emergency exit and the reed-switch alarm.
- Run the fault-injection test plan, record pass or fail with screenshots, and file bugs to the owner.
- Run the LLM workflow: write the prompts for each module and record at least 2 real prompt → bug → fix cycles for the logbook.
- Assemble the 6–10 page report and the final zip.
- **Bonus part:** write the main `sentry_agent.py` (serial thread, enrollment, OTP generation, CSV logging, offline handling) and run the agent part of the live demo.

## Roadmap: Dec 4 → presentation

There are six phases with three gates: the base demo works on Dec 12, the agent works on Dec 16, and code freezes on Dec 18. If a gate slips, cut the optional items (LLM layer, RTC, admin menu) before cutting rehearsal time. Tick tasks off as you finish them.

&#91;embedded content: Project 8 roadmap · 6 phases, 3 gates\]

Submitting on Dec 20 leaves at least one spare day even if our slot is Dec 21. A later slot only adds polish time.

### Phase 0 · Kickoff (Dec 4–5)

- [ ] Everyone: assign the four roles and create a shared GitHub repo (`firmware/`, `proteus/`, `agent/`, `docs/`)
- [ ] Everyone: install Proteus 8, Arduino IDE (libraries: Keypad, Wire, LiquidCrystal\_I2C, Crypto), Python 3 + pyserial, com0com
- [ ] Everyone: agree and freeze the interface contract (pins, EEPROM map, UART protocol)
- [ ] S2: first draft of the state diagram
- [ ] S4: threat model + test plan skeleton

### Phase 1 · Build in parallel (Dec 6–9)

- [ ] S1: full schematic wired and test sketch blinking all outputs; instruments placed
- [ ] S2: superloop scheduler + FSM skeleton running with fake key events on the serial port
- [ ] S3: keypad, LCD, 24C04 and relay drivers, each proven with its own test sketch in Proteus
- [ ] S4: watchdog + reset-cause code; first LLM prompt cycles logged; report skeleton

### Phase 2 · Integrate the base project (Dec 10–12)

- [ ] S2 + S3: merge FSM with drivers; PIN entry → hash → grant/deny works end to end
- [ ] S2: 3-strike lockout with doubling and persistence across a RESET
- [ ] S3: ring-buffer logging + `DUMP` on the Virtual Terminal
- [ ] S4: run test cases T1–T8 and file bugs
- [ ] **Gate M1 (Dec 12):** full base demo works with no agent

### Phase 3 · Build the agent (Dec 13–16)

- [ ] S1: COMPIM + virtual COM pair working in both directions
- [ ] S3: `AUTH`/heartbeat JSON out; `ACK`/`OTP`/`LOCKLVL` parsing in
- [ ] S4: `sentry_agent.py` serial thread, enrollment, OTP window, CSV log
- [ ] S2: risk scoring, thresholds and EMA adaptation tuned on our own typing data
- [ ] **Gate M2 (Dec 16):** an odd typing rhythm triggers an OTP, and killing the agent falls back to standalone mode

### Phase 4 · Harden and freeze (Dec 17–18)

- [ ] S4: run the full test plan T1–T14; all must pass
- [ ] S1: capture final scope, logic analyzer and I2C debugger screenshots
- [ ] S2 + S3: clean up the code: comments, no `delay()`, no magic numbers, all in `config.h`
- [ ] **Gate (Dec 18):** code freeze; only bug fixes after this

### Phase 5 · Report, slides and rehearsal (Dec 19–20)

- [ ] Everyone: write your own report section (S4 assembles, 6–10 pages)
- [ ] Everyone: build your own slide (4–6 slides total, exported to PDF)
- [ ] Everyone: 3 timed rehearsals, including the live fault demo, 5:00 hard stop
- [ ] S4: zip `Group XX Project 08.zip` and submit by Dec 20 evening
- [ ] Presentation day (Dec 21, 23 or 25): bring a charged laptop with Proteus licensed and com0com installed, plus a backup screen recording of the demo

## Safety invariants and fault-injection test plan (rubric: 15 pts)

Seven invariants must hold in every state. Fourteen tests show they hold. Student 4 owns this section, and each test needs a screenshot in the report.

### Safety invariants

1. **I1:** the relay is on only in UNLOCKED or EMERGENCY.
2. **I2:** UNLOCKED lasts at most 5 s. A hard timer enforces this even if the FSM misbehaves.
3. **I3:** in LOCKOUT, no key input can lead to a grant.
4. **I4:** fail\_count and lockout\_level survive a reset, so a power cycle cannot cancel a lockout.
5. **I5:** the plaintext PIN is never stored in EEPROM or sent on the UART. The buffer is wiped after hashing.
6. **I6:** an agent command can only make access stricter. The OTP is checked on the MCU.
7. **I7:** every grant, deny, lockout and fault writes exactly one log entry.

### Test plan

| ID | Fault injected / scenario | Expected result | Invariant |
| --- | --- | --- | --- |
| T1 | Correct PIN | Relay on 5 s, then relock; GRANT logged | I1, I2, I7 |
| T2 | 3 wrong PINs | 30 s lockout with countdown; keys ignored | I3 |
| T3 | 3 more wrong after T2 | 60 s lockout (doubling) | I3 |
| T4 | Press RESET during a lockout | Comes back still locked with the remaining level | I4 |
| T5 | `DUMP` after 25 events | Shows the newest 20, oldest first; no gaps or corrupt lines | I7 |
| T6 | RESET in the middle of a log write | Ring rebuilds from seq numbers; bad-CRC entry skipped and marked | I7 |
| T7 | Cut SDA with the switch | LOG FAULT on the LCD, EEPROM\_FAULT logged internally, door stays locked | I1 |
| T8 | Hold a key for 6 s | Stuck key flagged, no repeat input | — |
| T9 | Open the reed switch while locked | ALARM + siren, DOOR\_FORCED logged | I7 |
| T10 | Press the exit button | Immediate unlock (fail-safe egress), EMERGENCY\_EXIT logged | I1 |
| T11 | Debug build: `HANG` command enters `while(1)` | Watchdog resets within 1 s; WDT\_RESET logged at boot | — |
| T12 | Send 200 junk characters on the UART | Parser drops them; no crash, no overflow | — |
| T13 | Correct PIN typed with an unusual rhythm | Agent sends OTP; right OTP grants, wrong OTP denies | I6 |
| T14 | Stop the Python agent | AGENT\_OFFLINE logged within 3 s; base rules keep working | I6 |

The live demo uses T2, T4, T7 and T13. They are visual, fast, and show safety and the agent together.

Check whether your Proteus version keeps EEPROM contents between simulation runs. To be safe, demo persistence with the RESET button while the simulation keeps running. That resets the MCU like a power loss, but the EEPROM chip keeps its data.

## Final presentation: who says what (5 min + 2 min Q&A)

Each member gets about 70 s, and each one runs a piece of the live demo during their own slot. That way the demo fits inside the 5 minutes and nobody stands idle. The brief does not say clearly whether the demo counts inside the 5 minutes, so ask the instructor this week.

### Slide plan (5 slides, PDF)

1. Title + system architecture (AVR ↔ COMPIM ↔ Python agent) — Student 1
2. Proteus schematic + instrument captures — Student 1
3. FSM diagram + lockout and brute-force math — Student 2
4. Drivers, EEPROM ring buffer, LCD screens — Student 3
5. Safety invariants, agent loop, LLM logbook highlights — Student 4

### Student 1 · Hardware (0:00–1:10)

- **Say:** the problem (a brute-force-resistant door with an audit trail) in one sentence. Then the block diagram and why each part was chosen: the PCF8574 frees 6 pins, the BC547 drives the relay because the coil needs more current than an AVR pin can give, the flyback diode protects the transistor, and the 4.7 kΩ pull-ups are required by I2C.
- **Show live:** start the simulation and type a correct PIN. Point at the scope trace of the relay coil and at the I2C debugger showing the log write.

### Student 2 · FSM and math (1:10–2:20)

- **Say:** walk the FSM from IDLE → ENTRY → VERIFY to UNLOCKED, DENIED or LOCKOUT, and name the timed guards. Explain the doubling formula and the result: about 4 hours to crack with no lockout versus about 17 days with ours. Mention the salted hash and the constant-time compare.
- **Show live:** enter 3 wrong PINs. The LCD counts down 30 s while the LEDs and UART keep running, which proves the loop is non-blocking.

### Student 3 · Drivers and interface (2:20–3:30)

- **Say:** how the keypad scan and the 20 ms debounce work without `delay()`. How the ring buffer finds its head from sequence numbers after a reset. The CRC per entry, the page-safe I2C writes, and the LCD screens.
- **Show live:** type `DUMP` and read the 20 timestamped events on the Virtual Terminal.

### Student 4 · Safety, LLM and agent (3:30–5:00)

- **Say:** the invariants, especially I4 (a reset cannot cancel a lockout) and I6 (the agent can never open the door). One LLM bug and our fix. The Sense → Reason → Act → Adapt loop.
- **Show live:**
  1. Press RESET during the lockout: it comes back still locked.
  2. Type the correct PIN slowly and unevenly: the agent prints its risk score and sends an OTP, and entering the OTP grants access.
  3. Kill the agent: the AVR logs AGENT\_OFFLINE and keeps working.

### Likely defense questions

Each person must be able to answer the questions on their own subsystem.

| Owner | Question | Short answer |
| --- | --- | --- |
| S1 | Why the flyback diode? | The coil's di/dt spike on turn-off would destroy the transistor; the diode clamps it. We show both cases on the scope. |
| S1 | Why does the 24C04 answer at two I2C addresses? | It has 512 bytes in two 256-byte blocks; the block bit sits in the device address (0x50 / 0x51). |
| S1 | How did you verify signal integrity? | Scope on the coil and debug pin, logic analyzer on the keypad, I2C debugger showing ACKs. |
| S2 | Moore or Mealy, and why? | Moore-style outputs from an Extended FSM: the relay depends only on the state, so the invariants are easy to prove. |
| S2 | What happens when `millis()` overflows? | Unsigned subtraction `now - start` stays correct across the 49.7-day wrap. |
| S2 | Why hash and salt the PIN? | Someone who dumps the EEPROM gets no PIN; the salt stops a precomputed table of all 10^4 hashes. |
| S2 | Why constant-time compare? | An early-exit compare leaks how many bytes matched through its timing. |
| S3 | How does the scan avoid ghosting and bounce? | One row low at a time, columns pulled up; a key counts only after 2 stable scans. |
| S3 | What if power fails mid-write? | That entry fails its CRC and is skipped; the seq scan picks the last good entry. |
| S3 | Why no head pointer in EEPROM? | It would be rewritten on every event (wear) and could be corrupted mid-write. |
| S4 | What if the EEPROM disconnects? | NACK detected → LOG FAULT, fallback to internal EEPROM, door stays locked. |
| S4 | Why a 1 s watchdog? | Longer than the slowest loop pass (hash + LCD), short enough that a hang is caught quickly. |
| S4 | Can the agent be hacked to open the door? | No. It can only tighten rules or start an OTP that the MCU verifies; the relay logic is entirely on the AVR. |
| S4 | What did the LLM get wrong? | Use our real logbook examples. |

## Deliverables, report outline and LLM logbook

One zip, `Group XX Project 08.zip`, is due before the presentation. Our internal deadline is Dec 20. It must contain the four items below.

- [ ] `proteus/AccessLock.pdsprj`, runnable, with the `.hex` mapped to the MCU (S1)
- [ ] `firmware/AccessLock/` — `AccessLock.ino`, `config.h`, `fsm.*`, `scheduler.*`, `auth.*`, `keypad_drv.*`, `eeprom_log.*`, `lcd_ui.*`, `actuators.*`, `uart_proto.*`, `safety.*`, plus `agent/sentry_agent.py`, `sentry_model.py` and `requirements.txt` (S2, S3, S4)
- [ ] `report.pdf`, 6–10 pages (S4 assembles)
- [ ] `slides.pdf`, 4–6 slides (everyone)

### Report outline (6–10 pages)

1. Introduction and threat model (S4) — 0.5 page
2. System architecture and pin map (S1) — 1 page
3. Proteus schematic and instrument captures: scope, logic analyzer, I2C debugger (S1) — 1.5 pages
4. FSM diagram, transition table, math models, timing budget (S2) — 2 pages
5. Drivers, EEPROM layout and ring buffer, UART protocol, UI screens (S3) — 1.5 pages
6. Autonomous agent: loop, risk model, OTP flow, adaptation plots (S2 + S4) — 1.5 pages
7. Safety invariants and test results table (S4) — 1 page
8. LLM engineering logbook (S4, input from all) — 1 page

### LLM logbook (at least 2 cycles required)

Record real cycles as they happen. For each one, keep three things: the prompt and the AI's first output, the bug we saw in Proteus (with a screenshot), and our architectural fix. Do not invent entries; the defense will probe them.

These are bugs LLMs commonly produce for this project, so watch for them:

- **Blocking debounce:** keypad code with `delay(50)` freezes the lockout countdown and starves the watchdog. Fix: a timestamped debounce state.
- **Head pointer in one EEPROM byte:** wears out that cell and corrupts the log after a reset mid-write. Fix: sequence numbers + CRC.
- **`strcmp`/`memcmp` for the PIN:** a timing leak. Fix: constant-time compare.
- **24C04 page wrap:** writing an 8-byte entry across a 16-byte page boundary wraps to the page start. Fix: align entries, or split the write.
- **Wrong watchdog setup:** missing the `MCUSR` clear at boot causes a reset loop. Fix: clear `WDRF` and call `wdt_disable()` first.

### Prompts to start from (constrain each one)

- "ATmega328P, Arduino C, no `delay()`. Write a non-blocking 4x4 keypad scanner, called every 10 ms, with 2-sample debounce, that returns a key event and its `millis()` timestamp."
- "Write a 24C04 I2C driver with page-safe writes and ACK polling, plus a 20-entry ring buffer of 8-byte records (seq u16, ts u32, event u8, crc8). Rebuild the head at boot from the highest valid seq."
- "Write a Python agent with pyserial on COM2: a reader thread parses JSON lines; it scores keystroke cadence against a per-user mean/std profile and replies with ACK, OTP (salted SHA-256 hash only) or LOCKLVL."
