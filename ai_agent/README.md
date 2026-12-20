# Context-Aware Sentry AI Agent (`ai_agent/`)

- **Biometric Risk & EMA Adaptation Model (`sentry_model.py`):** Burak (Student 2) — **Ready & Verified**
- **Serial Bridge & Console/CSV Agent (`sentry_agent.py`):** Ata (Student 4)

---

## 1. JSON Serial Protocol with AVR Firmware (`drivers_hw.cpp`, `9600 baud, 8N1`)

> **Important Limit (`drivers_hw.cpp`):** Every line sent from the PC to the AVR **must end with `\n`** and be **shorter than 63 characters** (`format_avr_command()` in `sentry_model.py` enforces this automatically).

### AVR-to-PC Lines (TX)
1. **Heartbeat (Every `1 s`):**
   ```json
   {"type":"HB","st":"IDLE","tier":0}
   ```
   - The agent must reply immediately to every `HB` line with `{"cmd":"ACK"}\n`. If no line arrives for `3 seconds`, the AVR marks the agent **offline (`AGENT_OFFLINE`)** and continues operating standalone using the base PIN + Lockout rules (graceful degradation).
2. **Biometric Verification Request (Only when PIN is valid and agent is online):**
   ```json
   {"type":"AUTH_REQ","len":4,"fails":0,"tier":0,"dt":[185,210,192]}
   ```
   - `dt`: Inter-key flight times in milliseconds ($\Delta t_1, \dots, \Delta t_{L-1}$), `5 ms` resolution. Plaintext digits are never transmitted.
   - **Decision Window:** The agent must respond within **`1.5 seconds` (`1500 ms`)**; if it stays silent, a valid PIN unlocks the door on its own.
3. **Event and Audit Log Notifications:**
   ```json
   {"type":"EVENT","evt":"OTP_GRANTED","val":1}
   {"type":"LOG","seq":12,"t":145,"evt":"GRANT","det":4,"mem":"EXT"}
   ```

### PC-to-AVR Commands (RX)
- **Heartbeat Reply (not an access decision; keeps the link alive):** `{"cmd":"ACK"}\n`
- **Normal Cadence ($R < 2.0$ — No Objection):** `{"cmd":"ALLOW"}\n`
- **Suspicious Cadence ($2.0 \le R < 4.0$ — Request 4-Digit Dynamic OTP):** `{"cmd":"OTP","code":"4829"}\n`
- **Attack / Bot Speed ($R \ge 4.0$ or $\Delta t_i < 45\text{ ms}$):** `{"cmd":"LOCKOUT","sec":120}\n` *(Firmware enforces `max(formula, sec)` capped at `900 s`; the agent can never shorten a hardware lockout — Invariant I6).*
- **Request Audit Logs or Status:** `DUMP\n` or `STATUS\n` (`STATUS` includes a `stack_min_free` field; unknown fields are safely ignored by the agent.)
- **T11 (Watchdog):** Send `HANG\n`. When built with `DEBUG_HANG_CMD 1`, the MCU enters `while(1)`, resets via the watchdog after ~1 s, emits `{"type":"EVENT","evt":"WDT_RESET","val":1}` on boot, and records `WDT_RESET` in `DUMP`.

---

## 2. Using `sentry_model.py` from `sentry_agent.py` (Model API)

```python
import csv, json
from sentry_model import SentryBiometricModel, make_ack_line

model = SentryBiometricModel(enroll_target=5)  # Learns baseline profile over the first 5 genuine entries

def handle_avr_line(raw_line: str, ser, csv_writer):
    if not raw_line.startswith("{"):
        print("[AVR]", raw_line)  # DUMP output, etc.
        return

    pkt = json.loads(raw_line)
    ptype = pkt.get("type")

    if ptype == "HB":
        ser.write(make_ack_line().encode("ascii"))

    elif ptype == "AUTH_REQ":
        res = model.evaluate_auth_request(pkt)
        ser.write(res.avr_json_line.encode("ascii"))
        csv_writer.writerow(res.to_csv_row(dt_ms=pkt.get("dt", [])))

        if res.decision == "OTP":
            print(f"\n>>> [PHONE SMS / OTP] Enter on keypad: {res.otp_code}# <<<\n")
        else:
            print(f"[SENTRY] Decision={res.decision} | R={res.risk_score_r:.2f} | {res.reason}")

    elif ptype in ("EVENT", "LOG"):
        model.notify_firmware_event(pkt.get("evt", ""), int(pkt.get("val", 0)))
```

To run the model's unit self-tests:
```powershell
python ai_agent/sentry_model.py --selftest
```
