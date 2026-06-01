# Hardware tests

Manual hardware validation sketches for AutoTerra live here.

These tests are separate from production firmware. They validate wiring, libraries, pin assignments, signal levels, timing behavior, and module assumptions before those assumptions are relied on by production modules.

Hardware tests normally run locally on real hardware. They can document expected compile behavior and intended Serial output, but they cannot be fully validated in CI because the relevant sensors, actuators, signal levels, and timing behavior depend on the physical build.

## Related documentation

- [`../HARDWARE.md`](../HARDWARE.md) for wiring and pin map
- [`../SPEC.md`](../SPEC.md) for functional requirements
- [`../ROADMAP.md`](../ROADMAP.md) for validation tracking
- [`../libraries.txt`](../libraries.txt) for required libraries

## Compile checks

Run `scripts/setup-arduino` once per local machine before compile checks. All
AutoTerra worktrees reuse the same shared Arduino CLI toolchain. Normal compile
checks should not download, install, or update Arduino cores or libraries.

Root/default production compile:

- Windows: `.\scripts\check-arduino.ps1`
- Linux/macOS: `./scripts/check-arduino.sh`

The default sketch is `sketches/AutoTerraController`.

Hardware test compile:

- Windows PowerShell:
  - `$env:SKETCH = "hardware-tests/i2c-bus-scan"`
  - `.\scripts\check-arduino.ps1`
- Linux/macOS: `SKETCH=hardware-tests/i2c-bus-scan ./scripts/check-arduino.sh`

Compile checks use `--fqbn arduino:samd:nano_33_iot` by default, including for
hardware test folders. They do not use Arduino CLI profiles because profile
dependency handling can install missing dependencies.

If a future test needs a different board target, set `FQBN` deliberately when
running the check script.

If a compile check reports that the Arduino toolchain is not prepared, run the
setup script once:

- Windows: `.\scripts\setup-arduino.ps1`
- Linux/macOS: `./scripts/setup-arduino.sh`

Set `AUTOTERRA_ARDUINO_HOME` to override the default shared toolchain location.
Worktree-local generated files can be removed with `.\scripts\cleanup-worktree.ps1`
or `./scripts/cleanup-worktree.sh`. Automatic Codex cleanup should not run
`cleanup-arduino-toolchain`; that manual script removes the shared toolchain and
requires downloads during the next setup.

## Planned test order

1. `i2c-bus-scan`
2. `rtc-ds3231-at24c32`
3. `fan-pwm-tach`
4. `fan-pwm-calibration`
5. `fan-pwm-frequency-ab`
6. `sht45`
7. `ntc-water-temp`
8. `liquid-sensor`
9. `tcs34725`
10. `pump-relay`
11. `ir-output`

## General rules

- Keep tests small.
- Cover one hardware topic per test.
- Print clear Serial output.
- Document wiring before uploading a test sketch.
- Never test mains wiring from a sketch without a safe physical setup.
- Production firmware must not depend on test-only code.
- Each hardware test README is the primary place for wiring under test, exact sketch behavior, compile/upload instructions, expected Serial output, raw result lines, measured values, manual observations, and test-specific warnings or limitations.
- If a test confirms expected behavior without changing requirements, it can be referenced briefly in `ROADMAP.md` when useful.
- If a test changes requirements or a pin assignment, update the relevant hardware-test README with raw observations, `DECISIONS.md` with the accepted decision and rationale, `HARDWARE.md` / `SPEC.md` / `MODULES.md` with the new target state, and `ROADMAP.md` only for remaining follow-up work.
- Do not copy large raw result tables into `ROADMAP.md`.
- Do not place historical rationale only in test READMEs if it affects future design decisions; put the accepted rationale in `DECISIONS.md`.
