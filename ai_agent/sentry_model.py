"""
CMPE 420 / CMSE 423 - Project 8: Secure Keypad Access Lock & Context-Aware Sentry
Student 2 (Burak) Deliverable: Biometric Cadence Scoring, Risk Reasoning & EMA Adaptation

Implements the Sense -> Reason -> Act -> Adapt mathematical model specified in
the team roadmap and matches the UART JSON protocol in firmware/drivers_hw.cpp:
  - Cadence Z-score:  s = (1/n) * sum_i |dt_i - mu_i| / max(sigma_i, sigma_min)
  - Context Risk:     R = w1 * s + w2 * recent_fails + w3 * off_hours (+ bot penalty)
  - Decisions:
      R < 2.0         -> {"cmd":"ALLOW"}
      2.0 <= R < 4.0  -> {"cmd":"OTP","code":"XXXX"}  (4-digit CSPRNG via secrets)
      R >= 4.0 / bot  -> {"cmd":"LOCKOUT","sec":...}  (>= formula, capped at 900s)
  - Adaptation:       EMA update (alpha = 0.1) ONLY after genuine accepted entries.

All generated UART command lines are guaranteed < 64 bytes (drivers_hw.cpp RX limit).
"""

from __future__ import annotations

import datetime as _dt
import json
import math
import secrets
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Dict, List, Optional, Sequence


# ---- Firmware Protocol Constants (must match firmware/config.h) -------------
AVR_MAX_LINE_BYTES: int = 63       # drivers_hw.cpp g_rx_line is 64 bytes incl. '\0'
OTP_DIGITS: int = 4                # config.h: OTP_LEN = 4
BASE_LOCKOUT_SEC: int = 30         # config.h: BASE_LOCKOUT_SEC = 30
MAX_LOCKOUT_SEC: int = 900         # config.h: MAX_LOCKOUT_SEC = 900

# ---- Biometric & Risk Hyperparameters (Roadmap Section "Reason & Adapt") ----
DEFAULT_ENROLL_SAMPLES: int = 5    # Genuine entries before anomaly gating activates
EMA_ALPHA: float = 0.10            # Exponential moving average learning rate
SIGMA_FLOOR_MS: float = 25.0       # Minimum std-dev floor to prevent zero-division
MIN_HUMAN_DT_MS: int = 45          # Sub-45ms flight time => scripted/bot injection
MAX_PLAUSIBLE_DT_MS: int = 10000   # Matches PIN_INPUT_TIMEOUT_MS

WEIGHT_CADENCE: float = 1.0        # w1
WEIGHT_FAILS: float = 0.5          # w2 per recent failed attempt
WEIGHT_OFF_HOURS: float = 1.0      # w3 outside [WORK_HOUR_START, WORK_HOUR_END)
WORK_HOUR_START: int = 7           # 07:00
WORK_HOUR_END: int = 20            # 20:00

RISK_THRESHOLD_OTP: float = 2.0    # R < 2.0 -> ALLOW; 2.0 <= R < 4.0 -> OTP
RISK_THRESHOLD_LOCKOUT: float = 4.0


def format_avr_command(payload: Dict[str, Any]) -> str:
    """Serialize a command dict as a compact '\\n'-terminated line < 64 bytes."""
    compact = json.dumps(payload, separators=(",", ":"), ensure_ascii=True)
    if len(compact) >= AVR_MAX_LINE_BYTES:
        raise ValueError(f"AVR UART command exceeds 63 chars ({len(compact)}): {compact}")
    return compact + "\n"


def make_ack_line() -> str:
    """1 Hz heartbeat response required to keep the AVR agent link online."""
    return format_avr_command({"cmd": "ACK"})


def generate_otp_code(digits: int = OTP_DIGITS) -> str:
    """Generate a cryptographically random N-digit numeric OTP string."""
    upper = 10 ** digits
    return f"{secrets.randbelow(upper):0{digits}d}"


def compute_formula_lockout_sec(tier: int) -> int:
    """Mirror of fsm_compute_lockout_sec(tier): min(30 * 2^(k-1), 900)."""
    if tier <= 0:
        return BASE_LOCKOUT_SEC
    clamped = min(tier, 6)
    return min(BASE_LOCKOUT_SEC * (1 << (clamped - 1)), MAX_LOCKOUT_SEC)


@dataclass
class CadenceProfile:
    """Per-PIN-length keystroke flight-time statistics (mu_i, sigma_i in ms)."""
    intervals: int
    enroll_target: int = DEFAULT_ENROLL_SAMPLES
    sample_count: int = 0
    mu_ms: List[float] = field(default_factory=list)
    sigma_ms: List[float] = field(default_factory=list)
    _enroll_buffer: List[List[float]] = field(default_factory=list, repr=False)

    @property
    def is_enrolled(self) -> bool:
        return self.sample_count >= self.enroll_target and len(self.mu_ms) == self.intervals

    def score_cadence(self, dt_ms: Sequence[int | float]) -> float:
        """
        Compute mean normalized absolute deviation:
            s = (1/n) * sum_{i=1..n} |dt_i - mu_i| / max(sigma_i, SIGMA_FLOOR_MS)
        Returns 0.0 while still collecting initial enrollment samples.
        """
        if len(dt_ms) != self.intervals or not self.is_enrolled:
            return 0.0

        total_z = 0.0
        for dt_val, mu_val, sig_val in zip(dt_ms, self.mu_ms, self.sigma_ms):
            denom = max(sig_val, SIGMA_FLOOR_MS)
            total_z += abs(float(dt_val) - mu_val) / denom
        return total_z / float(self.intervals)

    def update_genuine(self, dt_ms: Sequence[int | float], alpha: float = EMA_ALPHA) -> None:
        """Update profile using initial batch statistics or EMA adaptation."""
        if len(dt_ms) != self.intervals:
            return
        vec = [float(x) for x in dt_ms]

        if not self.is_enrolled:
            self._enroll_buffer.append(vec)
            self.sample_count = len(self._enroll_buffer)
            # Recompute running mean and std across enrollment samples
            k = len(self._enroll_buffer)
            self.mu_ms = [
                sum(row[i] for row in self._enroll_buffer) / float(k)
                for i in range(self.intervals)
            ]
            if k >= 2:
                self.sigma_ms = [
                    max(
                        SIGMA_FLOOR_MS,
                        math.sqrt(
                            sum((row[i] - self.mu_ms[i]) ** 2 for row in self._enroll_buffer)
                            / float(k - 1)
                        ),
                    )
                    for i in range(self.intervals)
                ]
            else:
                self.sigma_ms = [SIGMA_FLOOR_MS * 2.0] * self.intervals
            return

        # Post-enrollment EMA adaptation (Roadmap: alpha = 0.1)
        self.sample_count += 1
        for i in range(self.intervals):
            deviation = abs(vec[i] - self.mu_ms[i])
            self.mu_ms[i] = (1.0 - alpha) * self.mu_ms[i] + alpha * vec[i]
            updated_sig = (1.0 - alpha) * self.sigma_ms[i] + alpha * deviation
            self.sigma_ms[i] = max(SIGMA_FLOOR_MS, updated_sig)

    def to_dict(self) -> Dict[str, Any]:
        return {
            "intervals": self.intervals,
            "enroll_target": self.enroll_target,
            "sample_count": self.sample_count,
            "mu_ms": [round(x, 2) for x in self.mu_ms],
            "sigma_ms": [round(x, 2) for x in self.sigma_ms],
            "enroll_buffer": self._enroll_buffer,
        }

    @classmethod
    def from_dict(cls, data: Dict[str, Any]) -> "CadenceProfile":
        prof = cls(
            intervals=int(data["intervals"]),
            enroll_target=int(data.get("enroll_target", DEFAULT_ENROLL_SAMPLES)),
            sample_count=int(data.get("sample_count", 0)),
            mu_ms=[float(x) for x in data.get("mu_ms", [])],
            sigma_ms=[float(x) for x in data.get("sigma_ms", [])],
        )
        prof._enroll_buffer = [[float(v) for v in row] for row in data.get("enroll_buffer", [])]
        return prof


@dataclass
class EvaluationResult:
    """Structured output of SentryBiometricModel.evaluate_auth_request()."""
    decision: str                  # "ALLOW", "OTP", or "LOCKOUT"
    avr_json_line: str             # Ready-to-send '\n'-terminated UART string (<64B)
    cadence_score_s: float         # Normalized biometric deviation s
    risk_score_r: float            # Combined contextual risk R
    enrolled: bool                 # Whether profile had completed enrollment before decision
    is_bot_speed: bool             # True if any dt_i < MIN_HUMAN_DT_MS
    off_hours: int                 # 1 if outside 07:00-20:00 else 0
    recent_fails: int              # Effective recent failure count used in R
    otp_code: Optional[str] = None # Populated only when decision == "OTP"
    lockout_sec: Optional[int] = None
    reason: str = ""

    def to_csv_row(self, timestamp_iso: Optional[str] = None, dt_ms: Sequence[int] = ()) -> Dict[str, Any]:
        """Row dictionary for agent_log.csv (used to plot adaptation in the report)."""
        ts = timestamp_iso or _dt.datetime.now().isoformat(timespec="seconds")
        return {
            "timestamp": ts,
            "dt_ms": ";".join(str(x) for x in dt_ms),
            "enrolled": int(self.enrolled),
            "cadence_s": round(self.cadence_score_s, 3),
            "recent_fails": self.recent_fails,
            "off_hours": self.off_hours,
            "bot_flag": int(self.is_bot_speed),
            "risk_R": round(self.risk_score_r, 3),
            "decision": self.decision,
            "reason": self.reason,
        }


class SentryBiometricModel:
    """
    Stateful Sense -> Reason -> Act -> Adapt reasoning engine for Project 8.

    Usage in Student 4's `sentry_agent.py`:
        model = SentryBiometricModel()
        # On {"type":"HB", ...}:
        ser.write(make_ack_line().encode("ascii"))
        # On {"type":"AUTH_REQ", ...}:
        res = model.evaluate_auth_request(packet)
        ser.write(res.avr_json_line.encode("ascii"))
        if res.decision == "OTP":
            print(f"[PHONE SMS] Enter OTP on keypad: {res.otp_code}#")
        # On {"type":"EVENT", "evt": ...}:
        model.notify_firmware_event(packet["evt"], packet.get("val", 0))
    """

    CSV_FIELDNAMES: List[str] = [
        "timestamp", "dt_ms", "enrolled", "cadence_s",
        "recent_fails", "off_hours", "bot_flag", "risk_R", "decision", "reason",
    ]

    def __init__(
        self,
        enroll_target: int = DEFAULT_ENROLL_SAMPLES,
        ema_alpha: float = EMA_ALPHA,
        w_cadence: float = WEIGHT_CADENCE,
        w_fails: float = WEIGHT_FAILS,
        w_off_hours: float = WEIGHT_OFF_HOURS,
    ) -> None:
        self.enroll_target = enroll_target
        self.ema_alpha = ema_alpha
        self.w_cadence = w_cadence
        self.w_fails = w_fails
        self.w_off_hours = w_off_hours

        self.profiles: Dict[int, CadenceProfile] = {}
        self.sliding_failures: int = 0
        self._pending_otp_dt: Optional[List[int]] = None
        self._pending_otp_intervals: Optional[int] = None

    def _get_profile(self, intervals: int) -> CadenceProfile:
        if intervals not in self.profiles:
            self.profiles[intervals] = CadenceProfile(
                intervals=intervals, enroll_target=self.enroll_target
            )
        return self.profiles[intervals]

    @staticmethod
    def is_off_hours(hour: Optional[int] = None) -> int:
        if hour is None:
            hour = _dt.datetime.now().hour
        return 1 if (hour < WORK_HOUR_START or hour >= WORK_HOUR_END) else 0

    def evaluate_auth_request(
        self,
        packet: Dict[str, Any],
        *,
        current_hour: Optional[int] = None,
    ) -> EvaluationResult:
        """
        Evaluate an AVR AUTH_REQ telemetry packet:
            {"type":"AUTH_REQ","len":4,"fails":0,"tier":0,"dt":[185,210,192]}
        """
        raw_dt = packet.get("dt", [])
        dt_ms: List[int] = [int(x) for x in raw_dt]
        pin_len = int(packet.get("len", len(dt_ms) + 1))
        avr_fails = int(packet.get("fails", 0))
        avr_tier = int(packet.get("tier", 0))

        intervals = max(1, pin_len - 1)
        if len(dt_ms) != intervals:
            intervals = max(1, len(dt_ms))

        profile = self._get_profile(intervals)
        was_enrolled = profile.is_enrolled

        # 1. Sense contextual features
        off_hours = self.is_off_hours(current_hour)
        effective_fails = max(avr_fails, self.sliding_failures)
        is_bot = any(dt < MIN_HUMAN_DT_MS for dt in dt_ms) or any(
            dt > MAX_PLAUSIBLE_DT_MS for dt in dt_ms
        )

        # 2. Reason: Cadence score s & total risk R
        cadence_s = profile.score_cadence(dt_ms) if len(dt_ms) == intervals else 0.0
        risk_r = (
            self.w_cadence * cadence_s
            + self.w_fails * float(effective_fails)
            + self.w_off_hours * float(off_hours)
        )
        if is_bot:
            risk_r = max(risk_r + RISK_THRESHOLD_LOCKOUT, 4.5)

        # Clear any stale pending OTP from an abandoned session
        self._pending_otp_dt = None
        self._pending_otp_intervals = None

        # 3. Act & 4. Adapt
        if is_bot or risk_r >= RISK_THRESHOLD_LOCKOUT:
            # Escalate lockout: never shorter than firmware's next tier formula (Invariant I6)
            next_tier = min(avr_tier + 1, 6)
            requested_sec = min( max(60, compute_formula_lockout_sec(next_tier + 1)), MAX_LOCKOUT_SEC )
            line = format_avr_command({"cmd": "LOCKOUT", "sec": requested_sec})
            reason = (
                f"Bot/scripted cadence (<{MIN_HUMAN_DT_MS}ms)"
                if is_bot
                else f"High risk R={risk_r:.2f} >= {RISK_THRESHOLD_LOCKOUT}"
            )
            self.sliding_failures += 1
            return EvaluationResult(
                decision="LOCKOUT",
                avr_json_line=line,
                cadence_score_s=cadence_s,
                risk_score_r=risk_r,
                enrolled=was_enrolled,
                is_bot_speed=is_bot,
                off_hours=off_hours,
                recent_fails=effective_fails,
                lockout_sec=requested_sec,
                reason=reason,
            )

        if risk_r >= RISK_THRESHOLD_OTP:
            otp = generate_otp_code(OTP_DIGITS)
            line = format_avr_command({"cmd": "OTP", "code": otp})
            # Hold dt_ms until firmware confirms OTP_GRANTED (never learn from unverified tries)
            self._pending_otp_dt = dt_ms
            self._pending_otp_intervals = intervals
            reason = (
                f"Suspicious cadence/context (s={cadence_s:.2f}, fails={effective_fails}, "
                f"off_hours={off_hours} -> R={risk_r:.2f})"
            )
            return EvaluationResult(
                decision="OTP",
                avr_json_line=line,
                cadence_score_s=cadence_s,
                risk_score_r=risk_r,
                enrolled=was_enrolled,
                is_bot_speed=False,
                off_hours=off_hours,
                recent_fails=effective_fails,
                otp_code=otp,
                reason=reason,
            )

        # Normal rhythm (or valid human enrollment sample) -> ALLOW & Adapt profile
        if len(dt_ms) == intervals:
            profile.update_genuine(dt_ms, alpha=self.ema_alpha)
        self.sliding_failures = 0

        phase_note = (
            f"EMA adapted (n={profile.sample_count})"
            if was_enrolled
            else f"Enrollment {profile.sample_count}/{profile.enroll_target}"
        )
        line = format_avr_command({"cmd": "ALLOW"})
        return EvaluationResult(
            decision="ALLOW",
            avr_json_line=line,
            cadence_score_s=cadence_s,
            risk_score_r=risk_r,
            enrolled=was_enrolled,
            is_bot_speed=False,
            off_hours=off_hours,
            recent_fails=effective_fails,
            reason=f"Low risk R={risk_r:.2f} ({phase_note})",
        )

    def notify_firmware_event(self, event_name: str, value: int = 0) -> None:
        """
        Feed AVR EVENT / LOG notifications back into the internal context model:
          - OTP_GRANTED / OTP_OK: commit deferred EMA adaptation & clear failures
          - OTP_FAILED / OTP_TIMEOUT / PIN_WRONG / PIN_ERR / LOCKOUT_SEC: increment suspicion
          - GRANT: clear sliding failures
        """
        _ = value
        evt = event_name.upper()
        if evt in ("OTP_GRANTED", "OTP_OK"):
            if self._pending_otp_dt is not None and self._pending_otp_intervals is not None:
                prof = self._get_profile(self._pending_otp_intervals)
                # Conservative half-rate adaptation on OTP-verified unusual cadence
                prof.update_genuine(self._pending_otp_dt, alpha=self.ema_alpha * 0.5)
            self._pending_otp_dt = None
            self._pending_otp_intervals = None
            self.sliding_failures = 0
        elif evt in ("OTP_FAILED", "OTP_FAIL", "OTP_TIMEOUT", "PIN_WRONG", "PIN_ERR"):
            self._pending_otp_dt = None
            self._pending_otp_intervals = None
            self.sliding_failures += 1
        elif evt == "GRANT":
            self.sliding_failures = 0

    def save_profile(self, path: str | Path) -> None:
        data = {
            "enroll_target": self.enroll_target,
            "ema_alpha": self.ema_alpha,
            "profiles": {str(k): v.to_dict() for k, v in self.profiles.items()},
        }
        Path(path).write_text(json.dumps(data, indent=2), encoding="utf-8")

    def load_profile(self, path: str | Path) -> None:
        raw = json.loads(Path(path).read_text(encoding="utf-8"))
        self.enroll_target = int(raw.get("enroll_target", self.enroll_target))
        self.ema_alpha = float(raw.get("ema_alpha", self.ema_alpha))
        self.profiles = {
            int(k): CadenceProfile.from_dict(v)
            for k, v in raw.get("profiles", {}).items()
        }


# ---- Self-Test & Interactive Walkthrough (`python sentry_model.py --selftest`)
def _run_selftest() -> int:
    print("=== Project 8 SentryBiometricModel Self-Test ===")
    model = SentryBiometricModel(enroll_target=5)

    # 1. Heartbeat ACK format check
    ack = make_ack_line()
    assert ack == '{"cmd":"ACK"}\n' and len(ack) < AVR_MAX_LINE_BYTES
    print("  [PASS] Heartbeat ACK format & <64B constraint")

    # 2. Enrollment (5 genuine 4-digit PIN entries around [200, 180, 210] ms during work hours)
    enroll_samples = [
        [195, 175, 205],
        [205, 185, 215],
        [190, 180, 200],
        [210, 172, 218],
        [200, 188, 212],
    ]
    for idx, dt in enumerate(enroll_samples, start=1):
        res = model.evaluate_auth_request(
            {"type": "AUTH_REQ", "len": 4, "fails": 0, "tier": 0, "dt": dt},
            current_hour=14,
        )
        assert res.decision == "ALLOW", f"Enroll #{idx} must ALLOW"
        assert res.avr_json_line == '{"cmd":"ALLOW"}\n'
    prof = model._get_profile(3)
    assert prof.is_enrolled
    print(f"  [PASS] 5-sample enrollment complete: mu={[round(x,1) for x in prof.mu_ms]} ms")

    # 3. Genuine rhythm -> Low risk -> ALLOW + EMA update
    mu_before = list(prof.mu_ms)
    res_ok = model.evaluate_auth_request(
        {"type": "AUTH_REQ", "len": 4, "fails": 0, "tier": 0, "dt": [220, 195, 230]},
        current_hour=15,
    )
    assert res_ok.decision == "ALLOW" and res_ok.risk_score_r < 2.0
    assert prof.mu_ms != mu_before
    print(f"  [PASS] Genuine cadence -> ALLOW (s={res_ok.cadence_score_s:.2f}, R={res_ok.risk_score_r:.2f}), EMA adapted")

    # 4. Hesitant shoulder-surfer rhythm (2.0 <= R < 4.0) -> OTP challenge, no premature EMA!
    mu_snapshot = list(prof.mu_ms)
    res_otp = model.evaluate_auth_request(
        {"type": "AUTH_REQ", "len": 4, "fails": 0, "tier": 0, "dt": [285, 255, 295]},
        current_hour=15,
    )
    assert res_otp.decision == "OTP"
    assert res_otp.otp_code is not None and len(res_otp.otp_code) == 4 and res_otp.otp_code.isdigit()
    assert len(res_otp.avr_json_line) <= AVR_MAX_LINE_BYTES
    assert prof.mu_ms == mu_snapshot, "Must NOT adapt profile before OTP passes!"
    print(f"  [PASS] Anomalous cadence -> OTP challenge ({res_otp.avr_json_line.strip()}, R={res_otp.risk_score_r:.2f})")

    # 5. Failed OTP must NOT poison biometric profile
    model.notify_firmware_event("OTP_FAILED")
    assert prof.mu_ms == mu_snapshot
    print("  [PASS] Failed OTP rejected from EMA profile (poisoning prevented)")

    # 6. Scripted bot speed (< 45 ms) -> Immediate LOCKOUT
    res_bot = model.evaluate_auth_request(
        {"type": "AUTH_REQ", "len": 4, "fails": 0, "tier": 1, "dt": [15, 20, 15]},
        current_hour=15,
    )
    assert res_bot.decision == "LOCKOUT" and res_bot.is_bot_speed
    assert (res_bot.lockout_sec or 0) >= 60
    assert len(res_bot.avr_json_line) <= AVR_MAX_LINE_BYTES
    print(f"  [PASS] Sub-45ms bot attack -> LOCKOUT ({res_bot.avr_json_line.strip()}, R={res_bot.risk_score_r:.2f})")

    # 7. Extreme shoulder-surfer / off-hours + recent fails (R >= 4.0) -> LOCKOUT
    res_high = model.evaluate_auth_request(
        {"type": "AUTH_REQ", "len": 4, "fails": 2, "tier": 0, "dt": [650, 700, 620]},
        current_hour=2,  # 02:00 AM off-hours
    )
    assert res_high.decision == "LOCKOUT" and res_high.risk_score_r >= 4.0
    print(f"  [PASS] Off-hours + fails + extreme cadence -> LOCKOUT (R={res_high.risk_score_r:.2f})")

    print("=== ALL 7 BIOMETRIC MODEL CHECKS PASSED ===")
    return 0


if __name__ == "__main__":
    if "--selftest" in sys.argv or len(sys.argv) == 1:
        raise SystemExit(_run_selftest())
