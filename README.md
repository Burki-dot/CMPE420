# CMPE 420 / CMSE 423 — Project 8: Secure Keypad Access Lock with EEPROM Audit Logger
### + Bonus: "Context-Aware Sentry" Autonomous Cyber-Physical Agent (Hardware-in-the-Loop)

Eastern Mediterranean University · Department of Computer Engineering · Embedded System Design · Fall 2026–2027

A PIN-protected door controller on an **ATmega328P (Arduino Uno, 16 MHz)**, fully simulated in **Proteus VSM**. It hashes the PIN with **salted SHA-256**, locks out brute-force attacks with an **exponential back-off (30 s → 60 s → … → 900 s)**, stores a tamper-evident **20-entry audit ring buffer in an I2C 24C04 EEPROM**, and dumps it on the **UART `DUMP` command**. The whole firmware is a **non-blocking, time-triggered superloop** (no `delay()` anywhere) driven by an **11-state Timed Extended FSM**.

For the **+10 % bonus**, the AVR streams JSON telemetry through **COMPIM ↔ com0com** to a **Python agent** on the host PC. The agent learns each user's **typing cadence (keystroke biometrics)** and, when the PIN is right but the rhythm is wrong, it issues a **dynamic OTP challenge** or forces a **lockout**: exactly the *"Context-Aware Sentry"* concept the assignment lists for Project 8.

| | |
|---|---|
| **MCU / tools** | ATmega328P @ 16 MHz · Proteus 8 · Arduino IDE 2.x (C++) · Python 3 + pyserial · com0com |
| **Firmware size** | Flash **21 864 B (67 %)** · static RAM **756 B (36 %)** · worst-case free stack **919 B** (measured in Proteus) |
| **Tests** | 13 / 13 in-scope Proteus fault-injection tests passed (T1–T14, T9 out of scope) · PC self-tests 30/30 (FSM), 47/47 (drivers), 7/7 (agent model), 6/6 (agent link) |
| **Bonus** | Bidirectional COMPIM link · anomaly detection · autonomous OTP / LOCKOUT decisions · EMA self-adaptation · graceful degradation when the agent is offline |

---

## Table of contents
1. [Team and roles](#1-team-and-roles)
2. [Assignment compliance: Project 8 requirements](#2-assignment-compliance-project-8-requirements)
3. [Bonus compliance: Autonomous Cyber-Physical Agent (+10 %)](#3-bonus-compliance-autonomous-cyber-physical-agent-10-)
4. [Grading rubric → where the evidence is](#4-grading-rubric--where-the-evidence-is)
5. [System architecture](#5-system-architecture)
6. [Hardware: Proteus schematic, BOM, pin map, instruments](#6-hardware-proteus-schematic-bom-pin-map-instruments)
7. [Formal model: 11-state Timed Extended FSM](#7-formal-model-11-state-timed-extended-fsm)
8. [Mathematical models and timing analysis](#8-mathematical-models-and-timing-analysis)
9. [Firmware architecture](#9-firmware-architecture)
10. [EEPROM layout and audit ring buffer](#10-eeprom-layout-and-audit-ring-buffer)
11. [UART / COMPIM protocol](#11-uart--compim-protocol)
12. [The Context-Aware Sentry agent (bonus)](#12-the-context-aware-sentry-agent-bonus)
13. [Safety invariants and fault-injection tests](#13-safety-invariants-and-fault-injection-tests)
14. [LLM engineering logbook (summary)](#14-llm-engineering-logbook-summary)
15. [How to build and run](#15-how-to-build-and-run)
16. [Live demo script (5-minute defense)](#16-live-demo-script-5-minute-defense)
17. [Deliverables checklist](#17-deliverables-checklist)
18. [Design decisions and known limitations](#18-design-decisions-and-known-limitations)
19. [Repository layout](#19-repository-layout)

---

## 1. Team and roles

The assignment requires four distinct roles. Each member also owns one part of the bonus.

| Role (assignment) | Member | Base project responsibility | Bonus share | Main files |
|---|---|---|---|---|
| **Student 1 — Hardware & Simulation Architect** | **Ilay** | Proteus schematic, relay driver + flyback diode, I2C bus, virtual instruments (Oscilloscope, Logic Analyser, DC Voltmeter, Virtual Terminal), fault-injection switch `I2C_CUT` | COMPIM + com0com virtual serial link | `proteus/` |
| **Student 2 — Core Algorithm & FSM Engineer** | **Burak** | Formal TEFSM, transition guards, non-blocking superloop, exponential lockout law, SHA-256, math models, timing budget | Risk-scoring and EMA adaptation model (with Ata) | `fsm.*`, `security_hash.*`, `.ino`, `docs/fsm_and_math_model.md` |
| **Student 3 — Peripherals & Interface Specialist** | **Ada** | Keypad scan + debounce, LM016L LCD screens, 24C04 driver + ring buffer, relay/buzzer, UART parser, `DUMP` / `STATUS` | Firmware side of the JSON link (heartbeat, `AUTH_REQ`, parsing agent commands), OTP entry screen | `drivers_hw.cpp`, `interfaces.h`, `tools/pc_driver_tester/` |
| **Student 4 — QA, Safety & LLM Lead** | **Ata** | Threat model, safety invariants, watchdog + emergency exit, fault-injection test plan, LLM logbook, technical report | Host agent `sentry_agent.py` (serial bridge, OTP "phone", CSV log) | `safety.*`, `ai_agent/`, `docs/threat_model_and_safety.md`, `docs/llm_logbook.md` |

**Presentation order (5 min, ~70 s each, all four speak):** Ilay (schematic + instruments) → Burak (FSM, equations, control logic) → Ada (drivers, timing, LCD/UI, `DUMP`) → Ata (safety invariants, fault injection, LLM workflow, agent decisions).

---

## 2. Assignment compliance: Project 8 requirements

Every item from the Project 8 box of the assignment, and where it is met.

### 2.1 Key tasks

| Assignment requirement | Status | How we meet it | Where |
|---|---|---|---|
| Wire 4x4 matrix keypad | ✅ | Proteus `KEYPAD-PHONE` (the exact part named in the BOM; in Proteus it is a 4x3 matrix: 0–9, `*`, `#`). Rows driven LOW one at a time, columns with pull-ups. | `proteus/`, `drivers_hw.cpp` |
| Wire door relay | ✅ | 5 V relay driven by a transistor on D12, **1N4007 flyback diode**, DC voltmeter across the coil (+4.41 V when energised). | `proteus/` |
| Wire I2C EEPROM | ✅ | **24C04** at address 0x50/0x51 on A4/A5 with 4.7 kΩ pull-ups, plus `I2C_CUT` switch on SCL for fault injection. | `proteus/` |
| PIN verification | ✅ | 4–6 digit PIN, `#` to confirm, `*` to clear, masked `****` on the LCD; **salted SHA-256** compared in constant time. | `fsm.cpp`, `security_hash.cpp` |
| 3-attempt exponential lockout (30 s lock) | ✅ | 3 wrong PINs → 30 s lockout; each further lockout doubles: `T = min(30·2^(k−1), 900) s`. Survives reset/power loss (stored in EEPROM). | `fsm.cpp`, `config.h` |
| Log last 20 access events to EEPROM ring buffer | ✅ | 20 × 8-byte records, each with a 16-bit sequence number, uptime timestamp, event code, detail and CRC-8. No head pointer (wear levelling + power-loss safe). | `drivers_hw.cpp` |
| Provide UART dump command | ✅ | `DUMP` prints the 20 records oldest → newest, non-blocking (one record per 10 ms tick). Also `STATUS`. | `drivers_hw.cpp` |

### 2.2 Recommended LLM prompt items

| Prompt item | Status | Notes |
|---|---|---|
| Access-control FSM in C with a keypad | ✅ | 11-state TEFSM (Section 7) |
| Hash the PIN before comparing to EEPROM | ✅ | `SHA-256(salt ‖ PIN)`, first 16 bytes stored; plaintext PIN never stored or sent, wiped from RAM after hashing |
| Lock the system for 30 s after 3 failed tries | ✅ | Tier 1 = 30 s, then exponential |
| Timestamped logs in an EEPROM ring buffer | ✅ | Timestamp = seconds since boot (24-bit). See [limitations](#18-design-decisions-and-known-limitations). |
| Output logs on a serial command | ✅ | `DUMP` |

### 2.3 Theoretical foundation

| Topic | Where it is covered |
|---|---|
| Embedded security threat model | 7 threats `TH-1`…`TH-7` in [`docs/threat_model_and_safety.md`](docs/threat_model_and_safety.md), summarised in Section 13 |
| Brute-force back-off rate limiting | Exponential lockout law + expected time-to-crack analysis (Section 8.1–8.2) |
| Cryptographic PIN hash comparison | FIPS 180-4 SHA-256 written from scratch for AVR, constants in `PROGMEM`, branch-free 16-byte XOR-OR compare (Section 8.5) |
| Circular non-volatile memory audit logs | Head-pointer-less ring with per-record CRC and wear-levelling lifetime analysis (Sections 8.4, 10) |

### 2.4 Proteus BOM

| BOM item (assignment) | Used | Proteus part / notes |
|---|---|---|
| ATMEGA328P | ✅ | `ATMEGA328P`, Clock = **16 MHz** |
| 4x4 KEYPAD-PHONE | ✅ | `KEYPAD-PHONE` (Proteus models it as 4x3) |
| I2C EEPROM (24C04 or internal AVR EEPROM) | ✅ **both** | 24C04 is the main store; the internal AVR EEPROM is the automatic **fallback log** while the 24C04 is unreachable |
| 5 V Relay (door strike solenoid) | ✅ | Relay + transistor + 1N4007 |
| LM016L LCD | ✅ | 4-bit parallel mode |
| BUZZER | ✅ | Non-blocking beeps on D13 |
| VIRTUAL TERMINAL (UART audit link) | ✅ | Listens on MCU TX; commands come in through COMPIM |
| *(bonus)* COMPIM | ✅ | `CNCA0` ↔ com0com ↔ `CNCB0` (Python) |

---

## 3. Bonus compliance: Autonomous Cyber-Physical Agent (+10 %)

The assignment's bonus concept for Project 8 is **"Context-Aware Sentry: uses typing cadence (biometrics); triggers dynamic OTP challenges"**. We implemented the recommended **two-layer Hardware-in-the-Loop architecture via Proteus COMPIM**.

### 3.1 Bonus criteria from the rubric

| Rubric bonus criterion | Status | Evidence |
|---|---|---|
| **Seamless bidirectional Proteus link** | ✅ | AVR → PC: heartbeat, `AUTH_REQ`, `EVENT`, `LOG`; PC → AVR: `ACK`, `ALLOW`, `OTP`, `LOCKOUT`, `DUMP`, `STATUS`. Live in Proteus (tests T13, T14). |
| **Autonomous reasoning** | ✅ | Contextual risk score `R` combines cadence anomaly, recent failures and time of day, and picks ALLOW / OTP / LOCKOUT on its own. |
| **Anomaly detection** | ✅ | Per-interval z-like cadence score `s`; bot-speed detection (any key interval < 45 ms). |
| **Dynamic setpoint self-adaptation** | ✅ | Cadence profile `(μᵢ, σᵢ)` updated by EMA (α = 0.1) after every *verified* entry; poisoning-resistant. Agent can raise lockout duration. |

### 3.2 Sense → Reason → Act → Adapt loop (assignment Section 3)

| Step | What the agent does |
|---|---|
| **1. Perceives** | Receives a heartbeat every 1 s and, after a correct PIN, the inter-key flight times `dt` (5 ms resolution). **The digits are never sent.** |
| **2. Internal model** | Per-user cadence profile: mean and spread of each key interval, learned over the first 5 genuine entries, stored in `sentry_profile.json`. |
| **3. Reasons** | `s = mean(|dtᵢ − μᵢ| / max(σᵢ, 25 ms))`, `R = 1.0·s + 0.5·recent_fails + 1.0·off_hours`. |
| **4. Acts & adapts** | `R < 2` → `ALLOW`; `2 ≤ R < 4` → 4-digit CSPRNG `OTP` shown on a simulated "phone"; `R ≥ 4` or bot speed → `LOCKOUT`. Profile adapts via EMA only on verified entries. |

### 3.3 Safety of the agent (why the base project never depends on it)
- **The agent can never open the door** (invariant I6). PIN verification always runs on the AVR; the agent can only make access *harder* (OTP or a longer lockout, never shorter, capped at 900 s).
- If the agent is silent for **3 s**, the AVR marks it `AGENT_OFFLINE` and the correct PIN alone opens the door (graceful degradation, test T14).
- If the agent is online but does not answer within **1.5 s**, the PIN alone opens the door.

---

## 4. Grading rubric → where the evidence is

| Rubric category | Pts | What we show | Evidence |
|---|---|---|---|
| **1. Theoretical modeling & FSM design** | 20 | 11-state Moore-style TEFSM with guards and timers, full transition table, 6 math models (lockout law, brute-force time, relay RL plant, EEPROM lifetime, SHA-256 compare, agent risk/EMA), superloop timing budget, `millis()` wrap-around proof | [`docs/fsm_and_math_model.md`](docs/fsm_and_math_model.md), [`docs/tefsm_11states_diagram.svg`](docs/tefsm_11states_diagram.svg), [`docs/project8_tefsm_11states.drawio`](docs/project8_tefsm_11states.drawio), [`docs/report_student2_sections.md`](docs/report_student2_sections.md) |
| **2. Proteus schematic & simulation** | 25 | Schematic in 6 labelled blocks, all BOM parts, Oscilloscope + Logic Analyser + DC Voltmeter + Virtual Terminal, COMPIM, live run with fault switch | [`proteus/project8_secure_lock.pdsprj`](proteus/project8_secure_lock.pdsprj), [`proteus/README.md`](proteus/README.md) |
| **3. Embedded code architecture** | 25 | Modular C++ (FSM / drivers / safety / hash behind `interfaces.h`), cooperative time-triggered scheduler, **zero `delay()`**, short ISR (INT0 sets a flag), bounded buffers, all constant text in flash, measured stack headroom | [`firmware/project8_secure_lock/`](firmware/project8_secure_lock/), [`CHANGES.md`](CHANGES.md) |
| **4. Safety, supervisory guards & edge cases** | 15 | 7 invariants, 13 Proteus fault-injection tests: EEPROM disconnect, stuck key, reset during lockout, emergency exit, 1 s hardware watchdog reset, UART junk, agent crash | [`docs/threat_model_and_safety.md`](docs/threat_model_and_safety.md), Section 13 |
| **5. Presentation & defense** | 15 | 5-min talk (all 4 speak), live demo with fault injection, LLM logbook with 4 real prompt-and-debug cycles | [`docs/llm_logbook.md`](docs/llm_logbook.md), [`docs/slide3_and_defense_student2.md`](docs/slide3_and_defense_student2.md), Section 16 |
| **Bonus: Autonomous agent** | +10 | See Section 3 and 12 | [`ai_agent/`](ai_agent/), [`docs/agent_adaptation_plot.png`](docs/agent_adaptation_plot.png) |

---

## 5. System architecture

```text
 ┌──────────────────────── PROTEUS VSM (Layer 1: real-time) ───────────────────────┐        ┌──────── HOST PC (Layer 2: agent) ────────┐
 │                                                                                  │        │                                          │
 │  KEYPAD-PHONE ──► keypad_scan (5 ms) ─┐                                          │        │  sentry_agent.py                         │
 │  EXIT button ──► INT0 ISR (flag) ─────┤                                          │        │   • reader thread, line reassembly       │
 │                                       ▼                                          │ COMPIM │   • ACK every heartbeat                  │
 │                         11-state TEFSM (20 ms) ──► relay (D12) ─ 1N4007, voltmeter│◄──────►│   • AUTH_REQ → sentry_model.py           │
 │                            │      ▲              ──► buzzer (D13)                 │ CNCA0  │       risk R, OTP / LOCKOUT / ALLOW     │
 │  24C04 EEPROM ◄─ I2C ─ auth A/B + audit ring     ──► LM016L LCD (200 ms)          │   ⇅    │       EMA adaptation, profile JSON      │
 │      (I2C_CUT on SCL)      │      │                                               │ com0com│   • "phone" OTP window, CSV log         │
 │                            ▼      │                                               │ CNCB0  │   • typed DUMP / STATUS passed through  │
 │               UART parser + JSON telemetry (10 ms) ──► Virtual Terminal (TX)      │        │                                          │
 │  1 s hardware watchdog · 5.1 s relay hard cut-off · SHA-256 · exponential lockout │        │  plot_agent_log.py → adaptation figure  │
 └──────────────────────────────────────────────────────────────────────────────────┘        └──────────────────────────────────────────┘
```

**Separation of authority:** everything that decides whether the door opens (PIN check, lockout timers, relay, audit log) runs on the AVR. The PC agent is supervisory and optional.

---

## 6. Hardware: Proteus schematic, BOM, pin map, instruments

### 6.1 Pin map (frozen in [`config.h`](firmware/project8_secure_lock/config.h); all 20 Uno pins are used)

| Component | Signal | Uno pin | ATmega328P | Notes |
|---|---|---|---|---|
| UART (COMPIM + Virtual Terminal) | RX / TX | D0 / D1 | PD0 / PD1 | 9600 baud, 8N1 |
| Emergency exit button | INT0 | D2 | PD2 | To GND, internal pull-up, falling edge |
| LCD | EN | D3 | PD3 | |
| Keypad rows R0–R3 | outputs | D4–D7 | PD4–PD7 | Driven LOW one at a time, others Hi-Z |
| Keypad columns C0–C2 | inputs | D8–D10 | PB0–PB2 | `INPUT_PULLUP` |
| LCD | RS | D11 | PB3 | RW tied to GND |
| Door relay | control | D12 | PB4 | HIGH = door unlocked (transistor + 1N4007) |
| Buzzer | control | D13 | PB5 | HIGH = on, non-blocking pulse |
| LCD | D4–D7 | A0–A3 | PC0–PC3 | 4-bit mode |
| 24C04 EEPROM | SDA / SCL | A4 / A5 | PC4 / PC5 | 4.7 kΩ pull-ups, `I2C_CUT` switch on **SCL** |
| RESET button | — | RESET | PC6 | Simulates power loss (test T4) |

> **Proteus setting:** double-click the ATMEGA328P and set **Clock Frequency = 16 MHz**. With the default 1 MHz the 9600-baud UART breaks and all timings run 16× slow. The MCU's **Program File** points to `project8_secure_lock.hex` with a **relative path**, so keep the `.pdsprj` and `.hex` in the same folder.

### 6.2 Schematic blocks
The schematic is split into six labelled blocks: `MCU + LCD`, `INPUTS: KEYPAD`, `INPUTS: EXIT + RESET`, `I2C BUS (EEPROM)`, `POWER STAGE: RELAY DRIVER + BUZZER`, `COMMS (UART / COMPIM)`.

### 6.3 Virtual instruments and verified readings

| Instrument | Connected to | Verified reading |
|---|---|---|
| **DC Voltmeter** | Across the relay coil (+5 V to `COIL_LOW`) | **0.00 V** idle → **+4.41 V** when unlocked (≈0.6 V drops across the transistor) |
| **Digital Oscilloscope** (DC) | A = `RELAY_CMD` (PB4), B = `COIL_LOW` | 5.0 s unlock pulse; A rises while B falls; flyback clamped by the diode |
| **Logic Analyser** | A0–A3 = keypad rows, A4 = SDA, A5 = SCL, A6 = MCU TX | I2C traffic and UART JSON frames visible at 0.25–0.5 ms/div |
| **Virtual Terminal** | MCU TX only (listen-only sniffer) | Live JSON telemetry and `DUMP` output |
| **I2C Debugger** | SDA / SCL (net labels, far left of the sheet) | Captured a page-safe auth write split at the 16-byte page boundary, ACK polling, and one 8-byte audit record |
| **COMPIM** | MCU RX/TX ↔ `CNCA0` | Bidirectional link to the Python agent |

**Why the Virtual Terminal only listens:** only one driver may drive the MCU RX line. COMPIM drives it, so commands (`DUMP`, `STATUS`, `HANG`) are typed in the agent console and forwarded through COMPIM.

---

## 7. Formal model: 11-state Timed Extended FSM

The controller is a **Timed Extended Automaton** `M = (S, s₀, V, Σ, G, δ)` with **Moore-style outputs**: the relay depends only on the current state (`UNLOCKED` or `EMERGENCY`), which makes safety invariants provable over the state space.

**States:** `BOOT`, `IDLE`, `PIN_ENTRY`, `VERIFY_LOCAL`, `AGENT_WAIT`, `OTP_ENTRY`, `UNLOCKED`, `DENIED`, `LOCKOUT`, `SAFE_FAULT`, `EMERGENCY`.
**Extended variables:** `pin_len`, `fail_count`, `lockout_tier`, `lockout_active`, `dt[]`, `agent_online`, state-entry timestamp.
**Clocks:** PIN inactivity 10 s, OTP window 20 s, unlock 5 s, denied feedback 1.8 s, lockout `T_lock(k)`, emergency 10 s, agent decision 1.5 s, agent offline 3 s.

```mermaid
stateDiagram-v2
    [*] --> BOOT
    BOOT --> LOCKOUT : lockout_active == 1 (anti-reset)
    BOOT --> IDLE : EEPROM OK & lockout_active == 0
    BOOT --> SAFE_FAULT : EEPROM / I2C error

    IDLE --> PIN_ENTRY : digit (len = 1)
    PIN_ENTRY --> PIN_ENTRY : digit & len < 6 (record dt)
    PIN_ENTRY --> IDLE : '*' (scrub RAM)
    PIN_ENTRY --> DENIED : timeout ≥ 10 s or ('#' & len < 4)
    PIN_ENTRY --> VERIFY_LOCAL : '#' & 4 ≤ len ≤ 6

    VERIFY_LOCAL --> DENIED : hash mismatch & fails < 3
    VERIFY_LOCAL --> LOCKOUT : hash mismatch & fails == 3 (tier++)
    VERIFY_LOCAL --> UNLOCKED : hash match & agent offline
    VERIFY_LOCAL --> AGENT_WAIT : hash match & agent online (send AUTH_REQ)

    AGENT_WAIT --> UNLOCKED : ALLOW, or no answer in 1.5 s, or agent drops
    AGENT_WAIT --> OTP_ENTRY : agent OTP
    AGENT_WAIT --> LOCKOUT : agent LOCKOUT (max(formula, sec))

    OTP_ENTRY --> UNLOCKED : '#' & OTP match
    OTP_ENTRY --> DENIED : wrong OTP or 20 s timeout (fails < 3)
    OTP_ENTRY --> LOCKOUT : wrong OTP or timeout (fails == 3)

    UNLOCKED --> IDLE : 5 s elapsed (relay off)
    DENIED --> IDLE : 1.8 s elapsed
    LOCKOUT --> IDLE : T_lock(k) elapsed

    IDLE --> SAFE_FAULT : EEPROM unhealthy
    PIN_ENTRY --> SAFE_FAULT : EEPROM unhealthy
    UNLOCKED --> SAFE_FAULT : EEPROM unhealthy (relay off)
    SAFE_FAULT --> BOOT : EEPROM recovered

    IDLE --> EMERGENCY : INT0 exit button
    LOCKOUT --> EMERGENCY : INT0 exit button
    EMERGENCY --> LOCKOUT : 10 s & lockout_active
    EMERGENCY --> IDLE : 10 s & !lockout_active
```

The publication-quality figure is [`docs/tefsm_11states_diagram.svg`](docs/tefsm_11states_diagram.svg) (draw.io source alongside). The full guard/action transition table is in [`docs/fsm_and_math_model.md`](docs/fsm_and_math_model.md).

---

## 8. Mathematical models and timing analysis

### 8.1 Exponential back-off law
After every series of 3 failed attempts the tier `k` increases:

$$T_{\text{lock}}(k) = \min\left(30 \cdot 2^{k-1},\ 900\right)\ \text{s}$$

`k = 1…6` → 30, 60, 120, 240, 480, 900 s (cap). Agent-requested lockouts use `min(max(T_lock(k), sec_agent), 900)`, so the agent can lengthen but never shorten a lockout.

### 8.2 Brute-force resistance
4-digit PIN, `N = 10⁴`, on average `N/2 = 5000` tries at ≈3 s each:
- **Without lockout:** 5000 × 3 s ≈ **4.17 hours**.
- **With our lockout:** ≈1666 lockout cycles; the first five total 930 s, the rest hit the 900 s cap → ≈ 1.51 × 10⁶ s ≈ **17.5 days**.
- **6-digit PIN:** ≈ **4.8 years**.

### 8.3 Physical plant: door-strike relay coil (first-order RL)

$$L\frac{di}{dt} + R\,i = V_{cc}\,u(t) \;\Rightarrow\; i(t) = \frac{V_{cc}}{R}\left(1 - e^{-t/\tau}\right),\quad \tau = \frac{L}{R}$$

At turn-off the back-EMF `v = L·di/dt` is clamped to ≈ Vcc + 0.7 V by the 1N4007 flyback diode, protecting the transistor (verified on the oscilloscope).

### 8.4 EEPROM wear-levelling lifetime
Records are spread evenly over `M = 20` slots (no head pointer). With `E` write cycles per cell and `e = 200` events/day:

$$\text{Lifetime}_{\text{days}} = \frac{E \cdot M}{e}$$

Internal AVR EEPROM (E = 10⁵): ≈ **27 years** · external 24C04 (E = 10⁶): ≈ **274 years**.

### 8.5 Salted SHA-256 and constant-time comparison

$$H = \text{SHA-256}(S \,\|\, \text{PIN})[0..15],\quad S = \texttt{0x434D5045}\ (\text{"CMPE"})$$

$$\Delta = \bigvee_{i=0}^{15} \left(H_{\text{cand}}[i] \oplus H_{\text{stored}}[i]\right),\quad \text{match} \iff \Delta = 0$$

All 16 bytes are always compared (no early exit → no timing side channel). Round constants live in flash; the message schedule uses a 16-word rolling window (~64 B of stack).

### 8.6 Agent risk and adaptation model
See Section 12.

### 8.7 Cooperative superloop timing budget

| Task | Period | Est. WCET | CPU load |
|---|---|---|---|
| `keypad_scan_task` | 5 ms | ~0.08 ms | 1.6 % |
| `uart_poll_task` | 10 ms | ~0.35 ms | 3.5 % |
| `actuator_update_task` | 10 ms | ~0.02 ms | 0.2 % |
| `fsm_update_task` | 20 ms | ~0.45 ms (~1.5 ms during SHA-256) | 2.3 % |
| `lcd_refresh_task` | 200 ms | ~1.40 ms (only when a line changed) | 0.7 % |
| heartbeat | 1000 ms | ~0.05 ms | < 0.1 % |
| **Total** | — | **~2.35 ms typical, < 4 ms peak** | **~8.4 %** (≫ 250× under the 1 s watchdog) |

**`millis()` wrap-around safety:** every timer is written as `(uint32_t)(now − start) >= period`, which is correct across the 49.7-day overflow by modular 2³² arithmetic.

---

## 9. Firmware architecture

### 9.1 Modules

| File | Owner | Responsibility |
|---|---|---|
| [`project8_secure_lock.ino`](firmware/project8_secure_lock/project8_secure_lock.ino) | S2 | `setup()` + non-blocking cooperative scheduler (task table above), watchdog kick |
| [`config.h`](firmware/project8_secure_lock/config.h) | all | Pin map, task periods, security/timing constants, feature flags |
| [`interfaces.h`](firmware/project8_secure_lock/interfaces.h) | all | Contract between FSM, drivers and safety; event codes; `FS("...")` flash-string helpers |
| [`fsm.h` / `fsm.cpp`](firmware/project8_secure_lock/fsm.cpp) | S2 | 11-state TEFSM, lockout law, OTP handling, failure counting |
| [`security_hash.h` / `.cpp`](firmware/project8_secure_lock/security_hash.cpp) | S2 | SHA-256 (FIPS 180-4), salted PIN hash, constant-time compare, secure memory wipe |
| [`drivers_hw.cpp`](firmware/project8_secure_lock/drivers_hw.cpp) | S3 | Keypad, LCD, 24C04 + internal-EEPROM fallback, audit ring, relay with hard cut-off, buzzer, UART parser, JSON telemetry, `DUMP`/`STATUS`/`HANG`, stack painting |
| [`drivers_mock.cpp`](firmware/project8_secure_lock/drivers_mock.cpp) | S2/S3 | Reference drivers for FSM bring-up (`USE_MOCK_DRIVERS 1`) |
| [`safety.h` / `.cpp`](firmware/project8_secure_lock/safety.cpp) | S4 | Reset-cause capture (`MCUSR`), 1 s watchdog, INT0 emergency-exit ISR |

### 9.2 Peripheral drivers (Student 3)
- **Keypad:** one row LOW at a time (others Hi-Z, so pressing two keys can't short rows), scanned every 5 ms; a key counts after **4 stable scans (20 ms debounce)** and only on the press edge, so holding a key never auto-repeats. Each press is timestamped for the cadence `dt`. A key held > 5 s raises `KEY_STUCK`. 4-slot key FIFO.
- **LCD:** 4-bit LM016L; the driver keeps a shadow copy and rewrites only lines that changed. Screens: `LOCKED / READY`, masked `****`, `ACCESS DENIED / Attempt n of 3`, `LOCKED [Tier k] Wait: XXs` countdown, `ACCESS GRANTED`, `CADENCE ALERT!` + OTP entry, `EMERGENCY EXIT`, `FAULT: I2C/MEM`.
- **24C04 EEPROM:** 100 kHz I2C, `Wire.setWireTimeout(3 ms)` so a stuck bus can't hang the MCU, page-safe writes (never cross a 16-byte page), ACK polling for the 5 ms write cycle, idle ACK probe every 0.5 s to detect a cut bus.
- **Relay:** energised only by the FSM in `UNLOCKED`/`EMERGENCY`, plus an **independent 5.1 s hard cut-off** in the driver in case the FSM ever hangs.
- **Buzzer:** timestamp-based non-blocking beeps.
- **UART:** fixed 64-byte line buffer, binary or overlong lines dropped whole, at most 32 bytes processed per 10 ms tick (junk can't starve the loop).

### 9.3 No `delay()`, clean ISRs, memory safety
- **No blocking calls:** every wait is a timestamp comparison; `DUMP` prints one record per tick.
- **ISRs:** INT0 only sets a flag; the FSM handles it in the next 20 ms tick.
- **RAM on a 2 KB MCU:** all constant text (LCD lines, JSON keys, event names, format strings) lives in flash via `FS("...")`/`PSTR`; GCC switch tables kept out of RAM; keypad tables in `PROGMEM`. Static RAM went **1789 B (87 %) → 756 B (36 %)**, which fixed a stack-overflow crash after PIN checks (LLM logbook cycle 3).
- **Measured stack headroom (stack painting):** at boot all free RAM is filled with `0xC5`; `STATUS` reports `stack_min_free`, the least free RAM ever seen. With the submitted hex, after correct and wrong PIN checks in Proteus (18 Dec), it reported **919 B free** (peak stack 373 of 1292 B); screenshot `docs/figures/STATUS_stack_min_free_919.jpg`.

---

## 10. EEPROM layout and audit ring buffer

### 10.1 24C04 map (512 B, two 256-byte blocks at I2C 0x50 / 0x51, 16-byte pages)

| Address | Size | Content |
|---|---|---|
| `0x000` | 3 B | Magic `A5 5A` + layout version `02` |
| `0x004` | 20 B | **Auth copy A**: PIN hash (16) + `fail_count`, `lockout_tier`, `lockout_active` + CRC-8 |
| `0x018` | 20 B | **Auth copy B** (identical) |
| `0x030` | 20 × 8 B | **Audit ring** `0x030–0x0CF` (8-byte records, page-aligned) |

**Why two auth copies:** a power loss can corrupt at most one; the good one is used and the bad one repaired. If both are bad, the door stays locked: the firmware **never** falls back to the factory PIN.

### 10.2 Audit record (8 bytes)

| Bytes | Field |
|---|---|
| 0–1 | Sequence number (16-bit, big-endian) |
| 2–4 | Uptime in seconds (24-bit) |
| 5 | Event code |
| 6 | Detail (e.g. attempt number, lockout seconds) |
| 7 | CRC-8 over bytes 0–6 |

**No head pointer:** at boot the firmware scans all 20 slots and takes the highest valid sequence number as the newest. This gives wear levelling (no cell rewritten on every event), power-loss safety (a torn record fails its CRC and is skipped), and an append-only, tamper-evident log.

**Fallback:** while the 24C04 is unreachable, records go to a ring in the **internal AVR EEPROM** and `DUMP` says `INTERNAL FALLBACK, 24C04 FAULT`.

### 10.3 Logged events
`BOOT`, `GRANT`, `PIN_WRONG`, `LOCKOUT_START`, `LOCKOUT_END`, `OTP_CHALLENGE`, `OTP_PASS`, `OTP_FAIL`, `AGENT_OFFLINE`, `AGENT_ONLINE`, `AGENT_LOCK`, `EEPROM_FAULT`, `EEPROM_RECOVERED`, `EMERGENCY_EXIT`, `WDT_RESET`.

---

## 11. UART / COMPIM protocol

9600 baud, 8N1, one line per message, `\n`-terminated, < 64 characters (PC → AVR). Factory PIN: **`1234`** (4–6 digits, `#` confirms, `*` clears).

### AVR → PC
| Message | When |
|---|---|
| `{"type":"HB","st":"IDLE","tier":0}` | Every 1 s |
| `{"type":"AUTH_REQ","len":4,"fails":0,"tier":0,"dt":[185,210,192]}` | After a **correct** PIN, only if the agent is online. `dt` = inter-key times in ms; digits are never sent |
| `{"type":"EVENT","evt":"LOCKOUT_SEC","val":30}` | State / security events |
| `{"type":"LOG","seq":12,"t":145,"evt":"GRANT","det":4,"mem":"EXT"}` | Copy of every audit record as it is written |
| `{"type":"STATUS","st":"IDLE","tier":0,"agent":1,"eeprom":"24C04","stack_min_free":919}` | Reply to `STATUS` |

### PC → AVR
| Command | Meaning |
|---|---|
| `{"cmd":"ACK"}` | Heartbeat reply (keeps the agent "online"; not a decision) |
| `{"cmd":"ALLOW"}` | No objection, open now |
| `{"cmd":"OTP","code":"4829"}` | Require this 4-digit OTP on the keypad within 20 s |
| `{"cmd":"LOCKOUT","sec":60}` | Force a lockout of `max(formula, sec)` ≤ 900 s |
| `DUMP` | Print the 20 audit records, oldest first |
| `STATUS` | Print state, tier, agent link, EEPROM health, free stack |
| `HANG` | **Debug only (test T11):** freeze the MCU so the watchdog resets it |

---

## 12. The Context-Aware Sentry agent (bonus)

**Files:** [`ai_agent/sentry_agent.py`](ai_agent/sentry_agent.py) (serial bridge, console, CSV log), [`ai_agent/sentry_model.py`](ai_agent/sentry_model.py) (biometric model), [`ai_agent/plot_agent_log.py`](ai_agent/plot_agent_log.py) (figure). Details in [`ai_agent/README.md`](ai_agent/README.md).

### 12.1 Model
For an `L`-digit PIN there are `n = L − 1` flight times `Δtᵢ`. After 5 enrolment entries:

$$s = \frac{1}{n}\sum_{i=1}^{n}\frac{|\Delta t_i - \mu_i|}{\max(\sigma_i,\,25\ \text{ms})}, \qquad R = 1.0\,s + 0.5\cdot\text{recent\_fails} + 1.0\cdot\text{off\_hours}$$

| Condition | Decision |
|---|---|
| `R < 2.0` | `ALLOW` + EMA update: `μᵢ ← 0.9 μᵢ + 0.1 Δtᵢ`, `σᵢ ← max(25, 0.9 σᵢ + 0.1 |Δtᵢ − μᵢ|)` |
| `2.0 ≤ R < 4.0` | `OTP` (4 digits from Python `secrets`); the profile is **not** updated until the OTP passes (anti-poisoning) |
| `R ≥ 4.0` or any `Δtᵢ < 45 ms` (bot speed) | `LOCKOUT` |

### 12.2 Live Proteus session (`ai_agent/agent_log.csv`, 13 entries, Dec 17)
- **Entries 1–5:** enrolment, `ALLOW`, R = 1.0–1.5.
- **Entries 6, 7, 9:** rhythm deliberately changed → s = 1.84 / 1.31 / 2.63 → R = 2.84 / 2.31 / 3.63 → **OTP**; correct OTP opened the door.
- **Entries 8, 10–12:** back to normal rhythm → s falls 0.95 → 0.64 → 0.50 (**EMA adaptation visible**), `ALLOW`.
- **Entry 13:** a 2276 ms pause → s = 3.64, R = 4.64 → **LOCKOUT 60 s**.

![Agent adaptation](docs/agent_adaptation_plot.png)

---

## 13. Safety invariants and fault-injection tests

### 13.1 Threat model (summary)
| ID | Threat | Defence |
|---|---|---|
| TH-1 | Keypad brute force | Exponential lockout (≈17.5 days for 4 digits) |
| TH-2 | Stolen / shoulder-surfed PIN, scripted entry | Agent cadence check → OTP or LOCKOUT |
| TH-3 | Reset or power cut to clear a lockout | Lockout state in EEPROM (A/B + CRC); BOOT resumes it |
| TH-4 | EEPROM read-out, timing side channel | Only salted hash stored; constant-time compare; RAM wiped |
| TH-5 | I2C bus cut / EEPROM tampering | 0.5 s ACK probe + Wire timeout → `SAFE_FAULT`, door locked, internal-EEPROM log |
| TH-6 | UART junk, agent crash or compromise | Bounded parser; agent can only tighten; offline after 3 s |
| TH-7 | Firmware hang, trapped occupant | 1 s watchdog, 5.1 s relay cut-off, INT0 emergency exit (10 s) |

### 13.2 Safety invariants
- **I1** Relay is energised **only** in `UNLOCKED` or `EMERGENCY`.
- **I2** `UNLOCKED` lasts ≤ 5 s; an independent 5.1 s driver cut-off backs this up.
- **I3** During `LOCKOUT` every key is discarded.
- **I4** Neither RESET nor the emergency button can cancel an active lockout.
- **I5** The plaintext PIN is never stored or transmitted and is wiped from RAM after hashing.
- **I6** The agent can never open the door; it can only require an OTP or lengthen a lockout.
- **I7** Every security event is logged with sequence number + CRC; torn writes are detected.

### 13.3 Test results

| ID | Fault / scenario | Expected | Proteus result |
|---|---|---|---|
| T1 | Correct PIN `1234#` | Relay 5 s (+4.41 V), `GRANT` logged | ✅ Passed |
| T2 | 3 wrong PINs | 30 s lockout, keys ignored | ✅ `LOCKED [Tier 1]`, `LOCKOUT_SEC 30` |
| T3 | 3 more wrong PINs | 60 s (tier 2) | ✅ `LOCKED [Tier 2]`, `LOCKOUT_SEC 60` |
| T4 | RESET during lockout | Lockout resumes after boot | ✅ `LOCKED [Tier 1]` after `BOOT` |
| T5 | `DUMP` after 25 events | Newest 20, oldest first, no gaps | ✅ `seq=28`…`seq=47` |
| T6 | Power loss mid-write (torn record) | Bad record skipped by CRC | ✅ PC driver test |
| T7 | Open / close `I2C_CUT` (SCL) | `FAULT: I2C/MEM`, relay off, fallback log; recovers when closed | ✅ `EEPROM_FAULT` → `EEPROM_RECOVERED` |
| T8 | Hold a key 6 s | One press, `KEY_STUCK` event | ✅ |
| ~~T9~~ | ~~Forced door (reed switch)~~ | Out of scope: not in the assignment BOM, no free pin | — |
| T10 | Emergency exit during lockout | 10 s open, then lockout resumes | ✅ `EMERGENCY EXIT`, +4.41 V, back to lockout |
| T11 | `HANG` (firmware freeze) | 1 s watchdog reset, `WDT_RESET` logged | ✅ Watchdog reset at 5.67 s sim time; `DUMP` shows `BOOT` then `WDT_RESET` |
| T12 | 200 junk bytes on UART | Line dropped, no crash, `STATUS` still answers | ✅ PC driver test |
| T13 | Correct PIN, odd rhythm, agent online | OTP challenge; wrong OTP = 1 failure; right OTP opens | ✅ `CADENCE ALERT!` → `OTP_PASS` → granted |
| T14 | Kill the agent (`Ctrl+C`) | `AGENT_OFFLINE` in 3 s; PIN alone still opens | ✅ |

Full plan with invariants per test: [`docs/threat_model_and_safety.md`](docs/threat_model_and_safety.md).

---

## 14. LLM engineering logbook (summary)

The assignment requires **at least two** prompt-and-debug cycles showing the AI output, the bug found and the team's fix. We documented **four** in [`docs/llm_logbook.md`](docs/llm_logbook.md):

| # | AI output | Bug found | Architectural fix |
|---|---|---|---|
| 1 | Lock FSM + hash + agent protocol | Lock **refused entry when the agent was silent** (base project depended on the bonus); non-cryptographic FNV-1a hash; 960 s cap; one wrong OTP caused an instant lockout | Agent made optional (`ALLOW/OTP/LOCKOUT`, 1.5 s window); salted SHA-256; 900 s cap; unified failure counting. FSM self-test 30/30 |
| 2 | Watchdog + INT0 code | `MCUSR` cleared before being read (reset cause lost); 2 s instead of 1 s; in Proteus, a known simulator bug disables the AVR watchdog after the first kick | Moved to `safety.cpp`; read `MCUSR` first; `WDTO_1S`; `PROTEUS_WDT_DEMO` flag for the simulator; T11 passed |
| 3 | Drivers with desktop-style string literals | **87 % RAM**; stack overflow crashed the MCU after every PIN check in Proteus | All constant text to flash (`FS()`), no switch tables in RAM, `PROGMEM` tables → **36 %**; stack painting proves 919 B headroom |
| 4 | Python `ser.readline()` with 100 ms timeout | Proteus runs slower than real time, so JSON lines were **split in half** | Byte buffer that parses only on `\n`, 2 KB overflow guard; agent self-test 6/6 |

AI usage rules for the team: [`docs/llm_usage_rules.md`](docs/llm_usage_rules.md).

---

## 15. How to build and run

Full step-by-step setup and demo check for each presenter's PC: [TEAM_SETUP_AGENT.md](TEAM_SETUP_AGENT.md)

### 15.1 Prerequisites
- **Proteus 8.13 or newer** (the `.pdsprj` was saved with 8.13; older versions may not open it). All parts are standard library models (ATMEGA328P, KEYPAD-PHONE, LM016L, M24C04, RELAY, BC547, 1N4007, COMPIM); no custom models or extra libraries are needed.
- **Arduino IDE 2.x** with *Arduino AVR Boards* (LiquidCrystal, Wire, EEPROM are built in)
- **Python 3.9+**: `python -m pip install -r ai_agent/requirements.txt` (pyserial). For the plot also `python -m pip install matplotlib`.
- **com0com** (bonus only) with the virtual pair **`CNCA0 ↔ CNCB0`** (the installer's default first pair). On Windows 10/11 use the signed build 2.2.2.0 (x64); unsigned builds are blocked by Secure Boot.
- *(optional)* any host `g++` for the PC test harnesses

### 15.2 Build the firmware (`.hex`)
1. Open `firmware/project8_secure_lock/project8_secure_lock.ino`.
2. **Tools → Board → Arduino Uno**.
3. **Sketch → Export Compiled Binary**. Expected output: *21864 bytes (67 %) flash, 756 bytes (36 %) RAM*.
4. Copy the `.hex` to `proteus/project8_secure_lock.hex` (the committed hex is already this exact build).

Or from the command line:
```powershell
arduino-cli compile --fqbn arduino:avr:uno --output-dir build firmware/project8_secure_lock
```

**Build flags (`config.h` / `drivers_hw.cpp`):**
| Flag | Demo value | Meaning |
|---|---|---|
| `USE_MOCK_DRIVERS` | `0` | `0` = real drivers (`drivers_hw.cpp`), `1` = mock drivers |
| `PROTEUS_WDT_DEMO` | `1` | `1` = work around the Proteus watchdog bug (watchdog armed by `HANG`); `0` = real chip (armed at boot, kicked every loop) |
| `DEBUG_HANG_CMD` | `1` | Enables the `HANG` command for T11; set `0` for a product |

### 15.3 Run the base project in Proteus
1. Open `proteus/project8_secure_lock.pdsprj` and press **Play**. (If Proteus offers to restore an autosave, answer **No**.)
2. The LCD shows `LOCKED / READY`. Type `1234#` on the keypad → `ACCESS GRANTED`, relay on for 5 s.
3. Type a wrong PIN three times → `LOCKED [Tier 1] Wait: 30s`.
4. Make sure `I2C_CUT` is **closed** before starting.

> With all instruments open Proteus runs at roughly 1/3–1/7 of real time, so a 30 s lockout takes about 1.5–3 real minutes.

### 15.4 Run the agent (bonus)
```powershell
python ai_agent/sentry_agent.py
```
Or double-click `run_agent.bat` in the repo root (it installs pyserial if needed). The default port is `\\.\CNCB0` on Windows; a bare `--port CNCB0` is prefixed automatically, because pyserial cannot open com0com names without `\\.\`. Other options: `--baud`, `--enroll N`, `--csv PATH`, `--profile PATH`, `--reset-profile`. Wait for `AGENT_ONLINE`; anything you type in the agent console (`DUMP`, `STATUS`, `HANG`) is forwarded to the board.

Regenerate the adaptation figure from the CSV log:
```powershell
python ai_agent/plot_agent_log.py
```

### 15.5 Tests without Proteus
```powershell
python ai_agent/sentry_model.py --selftest
```
```powershell
python ai_agent/sentry_agent.py --selftest
```
```powershell
g++ -std=c++14 -Wall -Wextra -Ifirmware/project8_secure_lock tools/pc_fsm_tester/pc_fsm_sim.cpp firmware/project8_secure_lock/fsm.cpp firmware/project8_secure_lock/security_hash.cpp -o tools/pc_fsm_tester/pc_fsm_sim.exe; .\tools\pc_fsm_tester\pc_fsm_sim.exe --selftest
```
```powershell
g++ -std=c++14 -Wall -Wextra -DUSE_MOCK_DRIVERS=0 -Itools/pc_driver_tester/fakes -Ifirmware/project8_secure_lock tools/pc_driver_tester/driver_test.cpp firmware/project8_secure_lock/drivers_hw.cpp firmware/project8_secure_lock/fsm.cpp firmware/project8_secure_lock/security_hash.cpp -o tools/pc_driver_tester/driver_test.exe; .\tools\pc_driver_tester\driver_test.exe
```
`pc_fsm_sim.exe` without `--selftest` is an interactive console version of the FSM. The driver tester runs the real `drivers_hw.cpp` against a simulated 24C04 (with page wrap and write-cycle NACKs), keypad and UART.

---

## 16. Live demo script (5-minute defense)

The assignment asks for a live simulation with a **dynamic fault injection** showing fail-safe recovery and agent adaptation.

| Step | Action | What the audience sees |
|---|---|---|
| 1 | Play; agent running on `CNCB0` | `AGENT_ONLINE`, heartbeats on the Virtual Terminal |
| 2 | `1234#` with normal rhythm | `ALLOW` → `ACCESS GRANTED`, voltmeter +4.41 V, scope 5 s pulse |
| 3 | `1234#` with an odd rhythm | Agent: `CADENCE ALERT!`, OTP on the "phone" → enter OTP → granted |
| 4 | 3 wrong PINs | `LOCKED [Tier 1]` countdown; keys ignored |
| 5 | Press RESET during lockout | Reboots straight back into the lockout (anti-reset) |
| 6 | **Fault:** open `I2C_CUT` | `FAULT: I2C/MEM`, relay off; close it → `EEPROM_RECOVERED` |
| 7 | **Fault:** `Ctrl+C` the agent | `AGENT_OFFLINE`; `1234#` still opens (graceful degradation) |
| 8 | Type `DUMP` | 20 timestamped records, oldest first |
| *(spare)* | Emergency button / `HANG` | 10 s exit that keeps the lockout / watchdog reset + `WDT_RESET` |

---

## 17. Deliverables checklist

Submit **one zip, `Group_XX_Project_08.zip`** (replace `XX` with our group number), **before the presentation**:

| # | Required item | Source in this repo | Status |
|---|---|---|---|
| 1 | Runnable `.pdsprj` with MCU hex mapped | `proteus/project8_secure_lock.pdsprj` + `proteus/project8_secure_lock.hex` (relative path, same folder) | ✅ Ready |
| 2 | Clean, commented C/C++ firmware (`.ino/.c/.h`) + Python agent | `firmware/project8_secure_lock/`, `ai_agent/` (+ `tools/` test harnesses) | ✅ Ready |
| 3 | Technical report PDF, 6–10 pages: FSM diagrams, plant equations, schematics, oscilloscope plots, LLM logbook | Section drafts in `docs/report_student1_sections.md` (2, 3), `docs/report_student2_sections.md` (4, 6 table), `docs/report_student4_sections.md` (1, 6, 7, 8); Student 3 section 5 from Ada; figures in `docs/figures/` | ⏳ Assemble into one PDF |
| 4 | Presentation slides PDF, 4–6 slides: architecture, FSM, results | Slides 1–2 ready (`docs/slides_1_2_student1.pptx` / `.pdf`); slide 3 notes in `docs/slide3_and_defense_student2.md`; slides 4 (Ada) and 5 (Ata) from their owners | ⏳ Merge and export to PDF |

**Report must include (rubric):** formal FSM diagram (`docs/tefsm_11states_diagram.svg`), plant equations (Section 8), Proteus schematic screenshot, oscilloscope relay trace, logic-analyser / I2C capture, test table, agent figure (`docs/agent_adaptation_plot.png`), and at least two LLM cycles with screenshots.

---

## 18. Design decisions and known limitations

We state these openly for the defense:

- **4x3 vs 4x4 keypad.** The assignment names `KEYPAD-PHONE`, which in Proteus is a 4x3 matrix (0–9, `*`, `#`). We use exactly that part; letters A–D are not needed.
- **All 20 pins used, so no reed switch, LEDs or debug pin.** None are in the Project 8 BOM. Fault-injection coverage comes from `I2C_CUT`, stuck key, RESET, emergency exit, `HANG`, UART junk and agent kill. The LCD shows every state.
- **Timestamps are uptime seconds**, not wall-clock time (no RTC in the BOM). Ordering across reboots comes from the sequence number. A `TIME <epoch>` command or DS1307 RTC would be the next step.
- **Watchdog in Proteus.** Proteus 8 has a known AVR bug: after `wdt_enable()`, any further watchdog instruction switches the watchdog off. The demo hex therefore uses `PROTEUS_WDT_DEMO 1` (watchdog armed by `HANG` to prove the reset path). On a real chip, `PROTEUS_WDT_DEMO 0` arms it at boot and kicks it every loop pass.
- **OTP sent in plain text over UART.** A simulation shortcut; the comparison still runs on the MCU in constant time. A product would send a salted hash of the OTP.
- **`DUMP` has no authentication.** A product would require an admin PIN.
- **Lockout countdown after an I2C fault** restarts from the full tier duration (elapsed time is not stored). This is the safe direction: never shorter.
- **Single user / factory PIN `1234`.** PIN change and multiple user slots were not required.

---

## 19. Repository layout

```text
CMPE420/
├── README.md                          This file
├── CHANGES.md                         Dated change log (who changed what, and why)
├── firmware/project8_secure_lock/     ATmega328P firmware (Arduino C++)
│   ├── project8_secure_lock.ino       Superloop scheduler
│   ├── config.h  interfaces.h         Pin map, constants, module contract
│   ├── fsm.h  fsm.cpp                 11-state TEFSM
│   ├── security_hash.h  .cpp          Salted SHA-256, constant-time compare
│   ├── drivers_hw.cpp                 Real drivers (keypad, LCD, 24C04, UART, relay, buzzer)
│   ├── drivers_mock.cpp               Mock drivers for FSM bring-up
│   └── safety.h  safety.cpp           Watchdog, reset cause, INT0 emergency exit
├── proteus/
│   ├── project8_secure_lock.pdsprj    Proteus 8 project (schematic + instruments)
│   ├── project8_secure_lock.hex       Firmware loaded by the MCU (relative path)
│   └── README.md                      Schematic notes and instrument readings
├── ai_agent/
│   ├── sentry_agent.py                Serial bridge + console + CSV log (bonus)
│   ├── sentry_model.py                Cadence biometrics, risk score, EMA
│   ├── plot_agent_log.py              Adaptation figure generator
│   ├── agent_log.csv                  Recorded live Proteus session
│   └── requirements.txt
├── docs/
│   ├── fsm_and_math_model.md          FSM, transition table, math models, timing
│   ├── tefsm_11states_diagram.svg     FSM figure (+ .drawio source)
│   ├── threat_model_and_safety.md     Threats, invariants, test plan T1–T14
│   ├── llm_logbook.md                 4 prompt-and-debug cycles
│   ├── llm_usage_rules.md             Team AI usage rules
│   ├── report_student2_sections.md    Report sections 4 + 6 (FSM, math)
│   ├── report_student4_sections.md    Report sections 1, 6, 7, 8 (safety, agent, logbook)
│   ├── report_student1_sections.md    Report sections 2 + 3 (architecture, schematic, captures)
│   ├── slides_1_2_student1.pptx/.pdf  Slides 1–2 (+ slides12_and_defense_student1.md)
│   ├── slide3_and_defense_student2.md Slide 3 + defense notes
│   ├── figures/                       Report figures (student1/ F1–F9, t11/, STATUS)
│   └── agent_adaptation_plot.png      Agent figure
└── tools/
    ├── pc_fsm_tester/                 FSM console simulator + self-test (no Proteus)
    └── pc_driver_tester/              Real drivers on PC with fake Arduino/Wire/EEPROM/LCD
```

**Team git rules:** only Student 1 edits and pushes the `.pdsprj` (binary-like file, merge conflicts); no `delay()` anywhere; every change goes in `CHANGES.md`; LLM mistakes and fixes go in `docs/llm_logbook.md`.
