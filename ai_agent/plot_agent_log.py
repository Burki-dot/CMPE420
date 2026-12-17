"""
CMPE 420 / CMSE 423 - Project 8: Secure Keypad Access Lock & Context-Aware Sentry
Student 4 (Ata) Deliverable: Report Section 6 & Slide 5 Plot Generator

Reads `ai_agent/agent_log.csv` (recorded during live Proteus simulation) and
generates a high-resolution 2-panel figure (`docs/agent_adaptation_plot.png`):
  1. Contextual Risk Score (R) and Cadence Anomaly Score (s) across attempts,
     showing enrollment, OTP (2.0 <= R < 4.0) and LOCKOUT (R >= 4.0) thresholds.
  2. Per-interval keystroke flight times (dt1, dt2, dt3 in ms) across attempts,
     illustrating baseline learning, EMA adaptation, and the anomalous spike.
"""

from __future__ import annotations

import argparse
import csv
from pathlib import Path
from typing import List

import matplotlib.pyplot as plt


HERE = Path(__file__).resolve().parent
DEFAULT_CSV = HERE / "agent_log.csv"
DEFAULT_OUT = HERE.parent / "docs" / "agent_adaptation_plot.png"


def load_log(csv_path: Path) -> dict:
    attempts: List[int] = []
    enrolled: List[int] = []
    cadence_s: List[float] = []
    risk_r: List[float] = []
    decisions: List[str] = []
    dt_cols: List[List[float]] = []

    with csv_path.open("r", encoding="utf-8") as f:
        reader = csv.DictReader(f)
        for idx, row in enumerate(reader, start=1):
            attempts.append(idx)
            enrolled.append(int(row["enrolled"]))
            cadence_s.append(float(row["cadence_s"]))
            risk_r.append(float(row["risk_R"]))
            decisions.append(row["decision"].strip().upper())
            parts = [float(x) for x in row["dt_ms"].split(";") if x.strip()]
            dt_cols.append(parts)

    return {
        "attempts": attempts,
        "enrolled": enrolled,
        "cadence_s": cadence_s,
        "risk_r": risk_r,
        "decisions": decisions,
        "dt_cols": dt_cols,
    }


def generate_plot(csv_path: Path, out_path: Path) -> None:
    data = load_log(csv_path)
    attempts = data["attempts"]
    if not attempts:
        raise ValueError(f"No data rows found in {csv_path}")

    enrolled = data["enrolled"]
    cadence_s = data["cadence_s"]
    risk_r = data["risk_r"]
    decisions = data["decisions"]
    dt_cols = data["dt_cols"]

    plt.rcParams.update({
        "font.size": 10,
        "axes.titlesize": 11.5,
        "axes.titleweight": "bold",
        "axes.grid": True,
        "grid.alpha": 0.3,
        "grid.linestyle": "--",
    })

    fig, (ax1, ax2) = plt.subplots(
        2, 1, figsize=(10.5, 7.2), sharex=True, gridspec_kw={"height_ratios": [1.15, 1.0]}
    )

    # Highlight enrollment phase (enrolled == 0)
    enroll_end = sum(1 for e in enrolled if e == 0)
    if enroll_end > 0:
        for ax in (ax1, ax2):
            ax.axvspan(0.6, enroll_end + 0.45, color="#DBEAFE", alpha=0.45, zorder=0)

    # ---- Panel 1: Cadence Score s and Risk Score R --------------------------
    ax1.plot(
        attempts, risk_r, color="#1E293B", linewidth=2.0, label="Total Risk Score $R$", zorder=3
    )
    ax1.plot(
        attempts,
        cadence_s,
        color="#2563EB",
        linewidth=1.7,
        linestyle="-.",
        marker="s",
        markersize=5,
        label="Cadence Anomaly Score $s$",
        zorder=3,
    )

    # Decision threshold lines
    ax1.axhline(2.0, color="#D97706", linestyle="--", linewidth=1.4, label="OTP Threshold ($R = 2.0$)")
    ax1.axhline(4.0, color="#DC2626", linestyle="--", linewidth=1.4, label="Lockout Threshold ($R = 4.0$)")

    # Color-coded decision markers on R
    color_map = {"ALLOW": "#16A34A", "OTP": "#D97706", "LOCKOUT": "#DC2626"}
    seen_labels = set()
    for x, y, dec in zip(attempts, risk_r, decisions):
        c = color_map.get(dec, "#475569")
        lbl = f"Decision: {dec}" if dec not in seen_labels else None
        seen_labels.add(dec)
        ax1.scatter([x], [y], color=c, edgecolor="white", linewidth=1.0, s=80, zorder=5, label=lbl)

    # Annotate key points cleanly without overlapping legend or threshold lines
    if enroll_end > 0:
        ax1.text(
            (0.6 + enroll_end + 0.45) / 2.0,
            0.42,
            "Enrollment Phase\n(First 5 Genuine)",
            ha="center",
            va="center",
            fontsize=8.5,
            color="#1D4ED8",
            fontweight="bold",
        )
    for x, y, dec in zip(attempts, risk_r, decisions):
        if dec == "OTP":
            offset = (28, -4) if y > 3.2 else (0, 10)
            ax1.annotate(
                f"{dec}\n({y:.2f})",
                xy=(x, y),
                xytext=offset,
                textcoords="offset points",
                ha="center",
                fontsize=8,
                fontweight="bold",
                color=color_map[dec],
            )
        elif dec == "LOCKOUT":
            ax1.annotate(
                f"{dec}\n({y:.2f})",
                xy=(x, y),
                xytext=(-18, 10),
                textcoords="offset points",
                ha="center",
                fontsize=8,
                fontweight="bold",
                color=color_map[dec],
            )

    ax1.set_ylabel("Score ($s$, $R$)")
    ax1.set_ylim(-0.25, max(max(risk_r) + 1.5, 6.2))
    ax1.set_title("Context-Aware Sentry: Biometric Cadence Score, Contextual Risk $R$ & Decisions")
    ax1.legend(loc="upper left", bbox_to_anchor=(0.01, 0.99), ncol=3, fontsize=8.3, framealpha=0.95)

    # ---- Panel 2: Keystroke Flight Times (dt1, dt2, dt3) --------------------
    max_intervals = max(len(row) for row in dt_cols)
    dt_colors = ["#0EA5E9", "#8B5CF6", "#10B981", "#F97316", "#EC4899"]
    dt_markers = ["o", "^", "D", "v", "P"]

    for i in range(max_intervals):
        vals = [row[i] if i < len(row) else float("nan") for row in dt_cols]
        ax2.plot(
            attempts,
            vals,
            color=dt_colors[i % len(dt_colors)],
            marker=dt_markers[i % len(dt_markers)],
            linewidth=1.6,
            markersize=5.5,
            label=rf"$\Delta t_{i + 1}$ (ms)",
        )

    # Highlight spike on lockout if present
    for x, row, dec in zip(attempts, dt_cols, decisions):
        if dec == "LOCKOUT" and row:
            peak_val = max(row)
            ax2.annotate(
                f"Spike: {int(peak_val)} ms",
                xy=(x, peak_val),
                xytext=(-105, -4),
                textcoords="offset points",
                fontsize=8.5,
                fontweight="bold",
                color="#DC2626",
                arrowprops={"arrowstyle": "->", "color": "#DC2626", "lw": 1.2},
            )

    ax2.set_xlabel("Authenticated PIN Attempt # (Proteus Live Session)")
    ax2.set_ylabel("Inter-Key Flight Time (ms)")
    ax2.set_xticks(attempts)
    ax2.set_title("5 ms-Resolution Keystroke Flight Times ($\\Delta t_i$) & Anomaly Detection")
    ax2.legend(loc="upper left", ncol=3, fontsize=8.5, framealpha=0.92)

    fig.tight_layout()
    out_path.parent.mkdir(parents=True, exist_ok=True)
    fig.savefig(out_path, dpi=300, bbox_inches="tight")
    plt.close(fig)
    print(f"Saved plot to {out_path} ({len(attempts)} attempts)")


def main() -> int:
    parser = argparse.ArgumentParser(description="Plot Sentry agent_log.csv metrics")
    parser.add_argument("--csv", type=Path, default=DEFAULT_CSV, help="Path to agent_log.csv")
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT, help="Output PNG path")
    args = parser.parse_args()
    generate_plot(args.csv, args.out)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
