"""
CMPE 420 / CMSE 423 - Project 8: Secure Keypad Access Lock & Context-Aware Sentry
Student 4 (Ata) Deliverable: Host PC Serial Bridge & Supervisory AI Agent

Bridges the Proteus COMPIM virtual serial link (CNCA0 <-> CNCB0, 9600 baud 8N1)
to Student 2's biometric risk & EMA engine (`sentry_model.py`):
  - Answers every 1 Hz AVR heartbeat {"type":"HB",...} with {"cmd":"ACK"}\n
  - Evaluates {"type":"AUTH_REQ",...} using SentryBiometricModel (<= 1.5 s window)
  - Displays a visible "Phone / SMS" OTP prompt when the agent issues an OTP
  - Feeds {"type":"EVENT",...} and {"type":"LOG",...} back into the model
  - Appends every decision to `agent_log.csv` and persists `sentry_profile.json`
  - Forwards console commands (DUMP, STATUS, HANG) to the AVR because the
    Proteus Virtual Terminal is listen-only on MCU TX.
"""

from __future__ import annotations

import argparse
import csv
import datetime as _dt
import json
import os
import sys
import threading
import time
from pathlib import Path
from typing import Any, BinaryIO, Optional

from sentry_model import (
    DEFAULT_ENROLL_SAMPLES,
    SentryBiometricModel,
    make_ack_line,
)

try:
    import serial  # type: ignore
except ImportError:  # Allow --selftest without pyserial installed
    serial = None


# On Windows, pyserial opens non-"COMx" names (like com0com's CNCB0) only with the \\.\ prefix.
DEFAULT_PORT = r"\\.\CNCB0" if os.name == "nt" else "CNCB0"
DEFAULT_BAUD = 9600
HERE = Path(__file__).resolve().parent
DEFAULT_LOG_CSV = HERE / "agent_log.csv"
DEFAULT_PROFILE_JSON = HERE / "sentry_profile.json"


class SentryAgentSession:
    """Thread-safe serial protocol handler for one AVR <-> PC Sentry session."""

    def __init__(
        self,
        ser: Any,
        model: SentryBiometricModel,
        csv_path: Path = DEFAULT_LOG_CSV,
        profile_path: Optional[Path] = DEFAULT_PROFILE_JSON,
    ) -> None:
        self.ser = ser
        self.model = model
        self.csv_path = csv_path
        self.profile_path = profile_path
        self._tx_lock = threading.Lock()
        self._csv_lock = threading.Lock()
        self._stop_event = threading.Event()
        self._ensure_csv_header()

    def _ensure_csv_header(self) -> None:
        if self.csv_path.exists() and self.csv_path.stat().st_size > 0:
            return
        self.csv_path.parent.mkdir(parents=True, exist_ok=True)
        with self.csv_path.open("w", newline="", encoding="utf-8") as f:
            writer = csv.DictWriter(f, fieldnames=SentryBiometricModel.CSV_FIELDNAMES)
            writer.writeheader()

    def _append_csv_row(self, row: dict[str, Any]) -> None:
        with self._csv_lock:
            self._ensure_csv_header()
            with self.csv_path.open("a", newline="", encoding="utf-8") as f:
                writer = csv.DictWriter(f, fieldnames=SentryBiometricModel.CSV_FIELDNAMES)
                writer.writerow(row)

    def _save_profile_safe(self) -> None:
        if self.profile_path is None:
            return
        try:
            self.model.save_profile(self.profile_path)
        except OSError as exc:
            print(f"[WARN] Could not save profile ({self.profile_path}): {exc}")

    def send_line(self, line: str) -> None:
        """Send an ASCII '\\n'-terminated line to the AVR safely."""
        payload = line if line.endswith("\n") else (line + "\n")
        raw = payload.encode("ascii", errors="replace")
        with self._tx_lock:
            self.ser.write(raw)
            if hasattr(self.ser, "flush"):
                self.ser.flush()

    def handle_avr_line(self, raw_line: str) -> None:
        """Process one newline-stripped line received from the AVR."""
        line = raw_line.strip()
        if not line:
            return

        # Plain-text output such as DUMP headers/records or boot diagnostics
        if not line.startswith("{"):
            print(f"[AVR] {line}")
            return

        try:
            pkt = json.loads(line)
        except json.JSONDecodeError:
            print(f"[AVR RAW] {line}")
            return

        if not isinstance(pkt, dict):
            print(f"[AVR RAW] {line}")
            return

        ptype = str(pkt.get("type", "")).upper()

        if ptype == "HB":
            self.send_line(make_ack_line())
            return

        if ptype == "AUTH_REQ":
            res = self.model.evaluate_auth_request(pkt)
            self.send_line(res.avr_json_line)

            dt_list = [int(x) for x in pkt.get("dt", [])]
            ts = _dt.datetime.now().isoformat(timespec="seconds")
            self._append_csv_row(res.to_csv_row(timestamp_iso=ts, dt_ms=dt_list))
            self._save_profile_safe()

            if res.decision == "OTP":
                print("\n" + "=" * 54)
                print("  [PHONE SMS / 2FA OTP CHALLENGE]")
                print(f"  Risk R = {res.risk_score_r:.2f} (s={res.cadence_score_s:.2f})")
                print(f"  Enter on keypad:  {res.otp_code}#")
                print("=" * 54 + "\n")
            elif res.decision == "LOCKOUT":
                print(
                    f"[SENTRY ALERT] Decision=LOCKOUT ({res.lockout_sec}s) | "
                    f"R={res.risk_score_r:.2f} | {res.reason}"
                )
            else:
                print(
                    f"[SENTRY] Decision=ALLOW | R={res.risk_score_r:.2f} | "
                    f"dt={dt_list} | {res.reason}"
                )
            return

        if ptype in ("EVENT", "LOG"):
            evt = str(pkt.get("evt", ""))
            val = int(pkt.get("val", pkt.get("det", 0)))
            self.model.notify_firmware_event(evt, val)
            if evt in ("OTP_GRANTED", "OTP_OK"):
                self._save_profile_safe()
            if ptype == "LOG":
                print(
                    f"[AUDIT LOG] seq={pkt.get('seq')} t={pkt.get('t')}s "
                    f"evt={evt} det={pkt.get('det')} mem={pkt.get('mem')}"
                )
            else:
                print(f"[AVR EVENT] evt={evt} val={val}")
            return

        if ptype == "STATUS":
            stack_info = (
                f" stack_min_free={pkt.get('stack_min_free')}B"
                if "stack_min_free" in pkt
                else ""
            )
            print(
                f"[AVR STATUS] state={pkt.get('st')} tier={pkt.get('tier')} "
                f"agent={pkt.get('agent')} eeprom={pkt.get('eeprom')}{stack_info}"
            )
            return

        if ptype == "BOOT":
            print(f"[AVR BOOT] {pkt}")
            return

        print(f"[AVR JSON] {pkt}")

    def reader_loop(self) -> None:
        """Continuously read complete '\\n'-terminated lines without splitting on timeout."""
        rx_buf = bytearray()
        while not self._stop_event.is_set():
            try:
                raw = self.ser.readline()
            except Exception as exc:
                if not self._stop_event.is_set():
                    print(f"[SERIAL ERROR] {exc}")
                break
            if not raw:
                continue
            if isinstance(raw, str):
                raw = raw.encode("ascii", errors="replace")
            rx_buf.extend(raw)
            if len(rx_buf) > 2048 and b"\n" not in rx_buf:
                rx_buf.clear()
                continue
            while b"\n" in rx_buf:
                line_bytes, _, rest = rx_buf.partition(b"\n")
                rx_buf = bytearray(rest)
                text = line_bytes.decode("ascii", errors="replace")
                self.handle_avr_line(text)

    def stop(self) -> None:
        self._stop_event.set()


def _print_banner(port: str, baud: int, model: SentryBiometricModel) -> None:
    print("=" * 64)
    print("  CMPE 420 Project 8 - Context-Aware Sentry Agent (Student 4)")
    print("=" * 64)
    print(f"  Serial Link : {port} @ {baud} baud, 8N1 (COMPIM <-> com0com)")
    print(f"  Enrollment  : {model.enroll_target} genuine entries | alpha={model.ema_alpha}")
    print(f"  CSV Log     : {DEFAULT_LOG_CSV}")
    print("  Commands    : DUMP | STATUS | HANG (debug) | /profile | /reset | /quit")
    print("                (Ctrl+C simulates agent crash/offline for Test T14)")
    print("=" * 64)


def _print_profiles(model: SentryBiometricModel) -> None:
    if not model.profiles:
        print("[PROFILE] No cadence profiles enrolled yet.")
        return
    for intervals, prof in sorted(model.profiles.items()):
        mu = [round(x, 1) for x in prof.mu_ms]
        sig = [round(x, 1) for x in prof.sigma_ms]
        print(
            f"[PROFILE] len={intervals + 1} digits | samples={prof.sample_count}/"
            f"{prof.enroll_target} enrolled={prof.is_enrolled} | mu={mu} ms | sigma={sig} ms"
        )


def run_agent(
    port: str,
    baud: int,
    enroll_target: int,
    csv_path: Path,
    profile_path: Path,
    reset_profile: bool,
) -> int:
    if serial is None:
        print(
            "[ERROR] pyserial is not installed. Run: pip install -r ai_agent/requirements.txt",
            file=sys.stderr,
        )
        return 1

    model = SentryBiometricModel(enroll_target=enroll_target)
    if reset_profile and profile_path.exists():
        profile_path.unlink()
        print(f"[PROFILE] Cleared saved profile: {profile_path}")
    elif profile_path.exists():
        try:
            model.load_profile(profile_path)
            print(f"[PROFILE] Loaded existing cadence profile from {profile_path}")
        except Exception as exc:
            print(f"[WARN] Could not load profile ({exc}); starting fresh.")

    if os.name == "nt" and not port.startswith("\\\\") and not port.upper().startswith("COM"):
        port = "\\\\.\\" + port  # CNCB0 -> \\.\CNCB0
    try:
        ser = serial.Serial(port=port, baudrate=baud, timeout=0.1)
    except Exception as exc:
        print(f"[ERROR] Failed to open serial port '{port}' @ {baud}: {exc}", file=sys.stderr)
        print("        Check com0com pair (CNCA0 <-> CNCB0) and Proteus COMPIM settings.")
        return 1

    _print_banner(port, baud, model)
    session = SentryAgentSession(ser=ser, model=model, csv_path=csv_path, profile_path=profile_path)
    reader = threading.Thread(target=session.reader_loop, daemon=True)
    reader.start()

    try:
        while reader.is_alive():
            try:
                user_in = input()
            except EOFError:
                time.sleep(0.2)
                continue

            cmd = user_in.strip()
            if not cmd:
                continue
            low = cmd.lower()
            if low in ("/quit", "quit", "exit"):
                break
            if low == "/profile":
                _print_profiles(model)
                continue
            if low == "/reset":
                model.profiles.clear()
                model.sliding_failures = 0
                if profile_path.exists():
                    profile_path.unlink()
                print("[PROFILE] Cadence profile reset.")
                continue

            # Forward firmware commands (DUMP, STATUS, HANG, etc.) to AVR over COMPIM
            session.send_line(cmd)
            print(f"[TX -> AVR] {cmd}")
    except KeyboardInterrupt:
        print("\n[AGENT OFFLINE] Interrupted by user (Test T14: AVR continues on base rules).")
    finally:
        session.stop()
        reader.join(timeout=1.0)
        try:
            ser.close()
        except Exception:
            pass

    return 0


# ---- Self-Test (runs without Proteus or pyserial using an in-memory serial) -
class _FakeSerial:
    def __init__(self, rx_chunks: Optional[list[bytes]] = None) -> None:
        self.tx_lines: list[str] = []
        self._rx_chunks: list[bytes] = list(rx_chunks or [])

    def readline(self) -> bytes:
        if not self._rx_chunks:
            return b""
        return self._rx_chunks.pop(0)

    def write(self, data: bytes) -> int:
        self.tx_lines.append(data.decode("ascii", errors="replace"))
        return len(data)

    def flush(self) -> None:
        pass


def _run_selftest() -> int:
    import tempfile

    print("=== Project 8 sentry_agent.py Self-Test ===")
    fake_ser = _FakeSerial()
    model = SentryBiometricModel(enroll_target=5)

    with tempfile.TemporaryDirectory() as tmpdir:
        tmp = Path(tmpdir)
        csv_file = tmp / "agent_log.csv"
        prof_file = tmp / "sentry_profile.json"
        session = SentryAgentSession(
            ser=fake_ser, model=model, csv_path=csv_file, profile_path=prof_file
        )

        # 1. Heartbeat -> ACK
        session.handle_avr_line('{"type":"HB","st":"IDLE","tier":0}')
        assert fake_ser.tx_lines[-1] == '{"cmd":"ACK"}\n'
        print("  [PASS] HB triggers {\"cmd\":\"ACK\"}")

        # 2. Enrollment (5 genuine samples) -> ALLOW + CSV + profile persisted
        for dt in ([195, 180, 205], [205, 185, 210], [190, 175, 200], [210, 182, 215], [200, 178, 208]):
            session.handle_avr_line(
                json.dumps({"type": "AUTH_REQ", "len": 4, "fails": 0, "tier": 0, "dt": dt})
            )
            assert fake_ser.tx_lines[-1] == '{"cmd":"ALLOW"}\n'
        assert prof_file.exists()
        print("  [PASS] 5-sample enrollment produces ALLOW + saves profile")

        # 3. Suspicious cadence (2.0 <= R < 4.0 at any hour) -> OTP + EVENT OTP_GRANTED updates profile
        session.handle_avr_line(
            json.dumps({"type": "AUTH_REQ", "len": 4, "fails": 0, "tier": 0, "dt": [255, 235, 265]})
        )
        otp_pkt = json.loads(fake_ser.tx_lines[-1])
        assert otp_pkt["cmd"] == "OTP" and len(otp_pkt["code"]) == 4 and len(fake_ser.tx_lines[-1]) <= 64
        session.handle_avr_line('{"type":"EVENT","evt":"OTP_GRANTED","val":1}')
        print(f"  [PASS] Suspicious cadence triggers OTP ({otp_pkt['code']}) and processes OTP_GRANTED")

        # 4. Bot cadence -> LOCKOUT
        session.handle_avr_line(
            json.dumps({"type": "AUTH_REQ", "len": 4, "fails": 0, "tier": 1, "dt": [12, 15, 18]})
        )
        lock_pkt = json.loads(fake_ser.tx_lines[-1])
        assert lock_pkt["cmd"] == "LOCKOUT" and lock_pkt["sec"] >= 60
        print(f"  [PASS] Bot speed triggers LOCKOUT ({lock_pkt['sec']}s)")

        # 5. CSV log check + non-JSON passthrough + STATUS stack_min_free
        session.handle_avr_line("--- AUDIT LOG DUMP (24C04) oldest first ---")
        session.handle_avr_line('{"type":"LOG","seq":1,"t":12,"evt":"GRANT","det":4,"mem":"EXT"}')
        session.handle_avr_line(
            '{"type":"STATUS","st":"IDLE","tier":0,"agent":1,"eeprom":"24C04","stack_min_free":1050}'
        )
        with csv_file.open("r", encoding="utf-8") as f:
            rows = list(csv.DictReader(f))
        assert len(rows) == 7
        print(f"  [PASS] agent_log.csv recorded {len(rows)} decision rows")

        # 6. Split-line buffering across timeout chunks
        split_ser = _FakeSerial(
            [
                b'{"type":"HB","st":"ID',
                b'LE","tier":0}\r\n',
            ]
        )
        split_session = SentryAgentSession(
            ser=split_ser, model=SentryBiometricModel(), csv_path=csv_file, profile_path=prof_file
        )
        t = threading.Thread(target=split_session.reader_loop, daemon=True)
        t.start()
        deadline = time.time() + 1.0
        while not split_ser.tx_lines and time.time() < deadline:
            time.sleep(0.01)
        split_session.stop()
        t.join(timeout=1.0)
        assert split_ser.tx_lines == ['{"cmd":"ACK"}\n']
        print("  [PASS] Split serial chunks reassembled until newline before JSON parse")

    print("=== ALL 6 SENTRY AGENT CHECKS PASSED ===")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(
        description="CMPE 420 Project 8 - Context-Aware Sentry Host Agent"
    )
    parser.add_argument("--port", default=DEFAULT_PORT, help=f"Serial port (default: {DEFAULT_PORT})")
    parser.add_argument("--baud", type=int, default=DEFAULT_BAUD, help="Baud rate (default: 9600)")
    parser.add_argument(
        "--enroll",
        type=int,
        default=DEFAULT_ENROLL_SAMPLES,
        help=f"Genuine entries required to enroll (default: {DEFAULT_ENROLL_SAMPLES})",
    )
    parser.add_argument("--csv", type=Path, default=DEFAULT_LOG_CSV, help="Output CSV log path")
    parser.add_argument("--profile", type=Path, default=DEFAULT_PROFILE_JSON, help="Cadence profile JSON path")
    parser.add_argument("--reset-profile", action="store_true", help="Delete saved cadence profile before start")
    parser.add_argument("--selftest", action="store_true", help="Run offline agent protocol self-test")
    args = parser.parse_args()

    if args.selftest:
        return _run_selftest()

    return run_agent(
        port=args.port,
        baud=args.baud,
        enroll_target=args.enroll,
        csv_path=args.csv,
        profile_path=args.profile,
        reset_profile=args.reset_profile,
    )


if __name__ == "__main__":
    raise SystemExit(main())
