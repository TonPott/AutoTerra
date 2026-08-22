#!/usr/bin/env python3
"""Train the AutoTerra TCS34725 RGBW forward model from an HA history CSV.

The export is long-form (entity_id,state,last_changed). Measurement Sequence is
used only as a commit marker. Raw exports are intentionally not stored here.
"""

from __future__ import annotations

import argparse
import csv
import hashlib
import json
import math
import re
import statistics
from dataclasses import dataclass
from datetime import datetime
from pathlib import Path
from typing import Iterable, Sequence

ROLE_SUFFIXES = {
    "identity": "_calibration_sketch",
    "active": "_calibration_active",
    "phase": "_calibration_phase",
    "kind": "_calibration_target_kind",
    "power": "_calibration_target_power",
    "target_r": "_calibration_target_red",
    "target_g": "_calibration_target_green",
    "target_b": "_calibration_target_blue",
    "target_w": "_calibration_target_white",
    "long_r": "_calibration_long_raw_red",
    "long_g": "_calibration_long_raw_green",
    "long_b": "_calibration_long_raw_blue",
    "long_c": "_calibration_long_raw_clear",
    "long_sat": "_calibration_long_saturated",
    "sequence": "_calibration_measurement_sequence",
}
REQUIRED = tuple(key for key in ROLE_SUFFIXES if key not in {"identity", "active"})


@dataclass
class Commit:
    timestamp: datetime
    boot: int
    run: int
    sequence: int
    identity: str
    phase: str
    kind: str
    power: bool
    target: tuple[int, int, int, int]
    raw: tuple[float, float, float, float]
    saturated: bool


def parse_time(value: str) -> datetime:
    return datetime.fromisoformat(value.replace("Z", "+00:00"))


def role_for(entity_id: str) -> str | None:
    for role, suffix in ROLE_SUFFIXES.items():
        if entity_id.endswith(suffix):
            return role
    return None


def state_bool(value: str) -> bool:
    return value.strip().lower() in {"on", "true", "1"}


def state_number(value: str) -> float:
    return float(value.replace(",", "."))


def load_commits(path: Path) -> list[Commit]:
    rows: list[tuple[datetime, str, str]] = []
    with path.open("r", encoding="utf-8-sig", newline="") as handle:
        for row in csv.DictReader(handle):
            role = role_for(row.get("entity_id", ""))
            if role is None:
                continue
            state = row.get("state", "")
            if state in {"", "unknown", "unavailable"}:
                continue
            rows.append((parse_time(row["last_changed"]), role, state))
    rows.sort(key=lambda item: item[0])

    current: dict[str, str] = {}
    commits: list[Commit] = []
    boot = 0
    run = 0
    previous_sequence: int | None = None
    previous_phase = ""
    for timestamp, role, state in rows:
        current[role] = state
        if role != "sequence" or any(key not in current for key in REQUIRED):
            continue
        try:
            sequence = int(round(state_number(state)))
            target = tuple(
                int(round(state_number(current[key])))
                for key in ("target_r", "target_g", "target_b", "target_w")
            )
            raw = tuple(
                state_number(current[key])
                for key in ("long_r", "long_g", "long_b", "long_c")
            )
        except ValueError:
            continue

        phase = current["phase"]
        if previous_sequence is None or sequence <= previous_sequence:
            boot += 1
            run += 1
            previous_phase = ""
        elif phase == "ROOM_ON" and previous_phase == "ROOM_OFF":
            run += 1
        previous_sequence = sequence
        previous_phase = phase
        commits.append(
            Commit(
                timestamp=timestamp,
                boot=boot,
                run=run,
                sequence=sequence,
                identity=current.get("identity", ""),
                phase=phase,
                kind=current["kind"],
                power=state_bool(current["power"]),
                target=target,
                raw=raw,
                saturated=state_bool(current["long_sat"]),
            )
        )
    return commits


def features(target: Sequence[int]) -> list[float]:
    r, g, b, w = (value / 10.0 for value in target)
    return [
        1.0, r, g, b, w,
        r * r, g * g, b * b, w * w,
        r * g, r * b, r * w, g * b, g * w, b * w,
    ]


def solve(matrix: list[list[float]], vector: list[float]) -> list[float]:
    size = len(vector)
    augmented = [matrix[row][:] + [vector[row]] for row in range(size)]
    for column in range(size):
        pivot = max(range(column, size), key=lambda row: abs(augmented[row][column]))
        if abs(augmented[pivot][column]) < 1e-12:
            raise ValueError("singular normal-equation matrix")
        augmented[column], augmented[pivot] = augmented[pivot], augmented[column]
        divisor = augmented[column][column]
        augmented[column] = [value / divisor for value in augmented[column]]
        for row in range(size):
            if row == column:
                continue
            factor = augmented[row][column]
            if factor == 0.0:
                continue
            augmented[row] = [
                value - factor * pivot_value
                for value, pivot_value in zip(augmented[row], augmented[column])
            ]
    return [augmented[row][-1] for row in range(size)]


def fit(samples: Sequence[tuple[list[float], tuple[float, ...]]], ridge: float) -> list[list[float]]:
    width = len(samples[0][0])
    xtx = [[0.0] * width for _ in range(width)]
    xty = [[0.0] * width for _ in range(4)]
    for x, y in samples:
        for row in range(width):
            for column in range(width):
                xtx[row][column] += x[row] * x[column]
            for channel in range(4):
                xty[channel][row] += x[row] * y[channel]
    for index in range(1, width):
        xtx[index][index] += ridge
    return [solve(xtx, values) for values in xty]


def predict(coefficients: Sequence[Sequence[float]], x: Sequence[float]) -> tuple[float, ...]:
    return tuple(sum(c * value for c, value in zip(row, x)) for row in coefficients)


def percentile(values: Sequence[float], fraction: float) -> float:
    ordered = sorted(values)
    if not ordered:
        return 0.0
    position = (len(ordered) - 1) * fraction
    low = int(math.floor(position))
    high = int(math.ceil(position))
    if low == high:
        return ordered[low]
    return ordered[low] * (high - position) + ordered[high] * (position - low)


def build_samples(commits: Sequence[Commit], identity_prefix: str):
    baselines: dict[tuple[int, str], tuple[float, ...]] = {}
    baseline_clear: list[float] = []
    for commit in commits:
        if identity_prefix and not commit.identity.startswith(identity_prefix):
            continue
        if commit.kind == "BASE" and not commit.power and not commit.saturated:
            baselines[(commit.run, commit.phase)] = commit.raw
            baseline_clear.append(commit.raw[3])

    samples = []
    skipped = {"identity": 0, "baseline": 0, "saturated": 0, "off": 0}
    for commit in commits:
        if identity_prefix and not commit.identity.startswith(identity_prefix):
            skipped["identity"] += 1
            continue
        baseline = baselines.get((commit.run, commit.phase))
        if baseline is None:
            skipped["baseline"] += 1
            continue
        if commit.saturated:
            skipped["saturated"] += 1
            continue
        if not commit.power or commit.kind == "BASE":
            skipped["off"] += 1
            continue
        delta = tuple(value - base for value, base in zip(commit.raw, baseline))
        samples.append((commit.run, features(commit.target), delta, commit))
    return samples, baseline_clear, skipped


def cross_validate(samples, ridge: float):
    runs = sorted({sample[0] for sample in samples})
    errors: list[tuple[float, float, float, float]] = []
    for held_out in runs:
        train = [(x, y) for run, x, y, _ in samples if run != held_out]
        test = [(x, y) for run, x, y, _ in samples if run == held_out]
        if not train or not test:
            continue
        coefficients = fit(train, ridge)
        for x, y in test:
            estimated = predict(coefficients, x)
            errors.append(tuple(actual - value for actual, value in zip(y, estimated)))
    if not errors:
        coefficients = fit([(x, y) for _, x, y, _ in samples], ridge)
        for _, x, y, _ in samples:
            estimated = predict(coefficients, x)
            errors.append(tuple(actual - value for actual, value in zip(y, estimated)))
    return errors


def cpp_float(value: float) -> str:
    if abs(value) < 0.0000005:
        value = 0.0
    rendered = f"{value:.8g}"
    if "." not in rendered and "e" not in rendered.lower():
        rendered += ".0"
    return rendered + "f"


def write_header(path: Path, coefficients, scales, match_threshold, mismatch_threshold,
                 min_signal, baseline_range, fingerprint, sample_count, run_count):
    rows = ",\n".join(
        "  {" + ", ".join(cpp_float(value) for value in row) + "}"
        for row in coefficients
    )
    text = f"""// Generated by analysis/tcs-rgbw-model/train_model.py. Do not edit.\n#pragma once\n\n#include <Arduino.h>\n\nnamespace TcsRgbwModelData {{\nconstexpr char MODEL_VERSION[] = \"tcs-rgbw-q2-{fingerprint[:12]}\";\nconstexpr char TRAINING_FINGERPRINT[] = \"{fingerprint}\";\nconstexpr uint16_t TRAINING_SAMPLE_COUNT = {sample_count};\nconstexpr uint8_t TRAINING_RUN_COUNT = {run_count};\nconstexpr uint8_t FEATURE_COUNT = 15;\nconstexpr float COEFFICIENTS[4][FEATURE_COUNT] = {{\n{rows}\n}};\nconstexpr float RESIDUAL_SCALE[4] = {{{', '.join(cpp_float(value) for value in scales)}}};\nconstexpr float MATCH_THRESHOLD = {cpp_float(match_threshold)};\nconstexpr float MISMATCH_THRESHOLD = {cpp_float(mismatch_threshold)};\nconstexpr float MIN_EXPECTED_NORM = {cpp_float(min_signal)};\nconstexpr float BASELINE_CLEAR_MIN = {cpp_float(baseline_range[0])};\nconstexpr float BASELINE_CLEAR_MAX = {cpp_float(baseline_range[1])};\n}}  // namespace TcsRgbwModelData\n"""
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="ascii")


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("csv", type=Path, help="Home Assistant long-form history export")
    parser.add_argument("--output", type=Path, required=True, help="generated model-data.h")
    parser.add_argument("--identity-prefix", default="16_ha-tcs-rgbw-calibration")
    parser.add_argument("--ridge", type=float, default=1e-4)
    parser.add_argument("--report", type=Path)
    parser.add_argument("--holdout-source", type=Path)
    args = parser.parse_args()

    commits = load_commits(args.csv)
    samples, baseline_clear, skipped = build_samples(commits, args.identity_prefix)
    if len(samples) < 100 or len({sample[0] for sample in samples}) < 2:
        raise SystemExit("Need at least 100 usable samples from at least two independent runs")

    errors = cross_validate(samples, args.ridge)
    scales = [
        max(1.0, math.sqrt(statistics.fmean(error[channel] ** 2 for error in errors)))
        for channel in range(4)
    ]
    normalized = [
        math.sqrt(statistics.fmean((error[channel] / scales[channel]) ** 2 for channel in range(4)))
        for error in errors
    ]
    coefficients = fit([(x, y) for _, x, y, _ in samples], args.ridge)
    expected_norms = []
    for _, x, _, commit in samples:
        if max(commit.target) <= 2:
            predicted = predict(coefficients, x)
            expected_norms.append(math.sqrt(statistics.fmean((predicted[i] / scales[i]) ** 2 for i in range(4))))

    holdout_report = None
    if args.holdout_source:
        source = args.holdout_source.read_text(encoding="utf-8")
        parsed = [
            ((int(r), int(g), int(b), int(w)), code)
            for r, g, b, w, code in re.findall(
                r'\{\{(\d+),\s*(\d+),\s*(\d+),\s*(\d+)\},\s*"([^"]+)"',
                source,
            )
        ]
        holdouts = [
            target for target, code in parsed
            if code.startswith(("WEAK_", "SPACE_"))
        ]
        trained_targets = {sample[3].target for sample in samples}
        overlap = sorted(set(holdouts) & trained_targets)
        if len(holdouts) != 64 or len(set(holdouts)) != 64:
            raise SystemExit(
                "Holdout source must contain 64 unique WEAK_/SPACE_ targets"
            )
        if overlap:
            raise SystemExit(f"Holdout targets overlap training data: {overlap}")
        holdout_report = {"count": len(holdouts), "training_overlap": 0}

    fingerprint_payload = json.dumps(
        [
            [sample[0], sample[3].sequence, sample[3].phase, sample[3].target,
             [round(value, 4) for value in sample[2]]]
            for sample in samples
        ],
        separators=(",", ":"),
    ).encode("ascii")
    fingerprint = hashlib.sha256(fingerprint_payload).hexdigest()
    match_threshold = max(1.0, percentile(normalized, 0.95))
    mismatch_threshold = max(match_threshold * 1.5, percentile(normalized, 0.99))
    min_signal = max(1.0, percentile(expected_norms, 0.10) if expected_norms else 1.0)
    baseline_range = (min(baseline_clear), max(baseline_clear))
    run_count = len({sample[0] for sample in samples})
    write_header(
        args.output, coefficients, scales, match_threshold, mismatch_threshold,
        min_signal, baseline_range, fingerprint, len(samples), run_count,
    )

    report = {
        "commits": len(commits),
        "samples": len(samples),
        "runs": run_count,
        "skipped": skipped,
        "residual_scale": scales,
        "normalized_residual_p50": percentile(normalized, 0.50),
        "normalized_residual_p95": percentile(normalized, 0.95),
        "normalized_residual_p99": percentile(normalized, 0.99),
        "match_threshold": match_threshold,
        "mismatch_threshold": mismatch_threshold,
        "minimum_expected_norm": min_signal,
        "baseline_clear_range": baseline_range,
        "fingerprint": fingerprint,
        "holdout_check": holdout_report,
    }
    rendered = json.dumps(report, indent=2)
    print(rendered)
    if args.report:
        args.report.write_text(rendered + "\n", encoding="ascii")


if __name__ == "__main__":
    main()