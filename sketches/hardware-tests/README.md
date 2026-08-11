# Hardware tests

Manual hardware validation sketches for AutoTerra live here.

These tests are separate from production firmware. They validate wiring, libraries, pin assignments, signal levels, timing behavior, and module assumptions before those assumptions are relied on by production modules.

Hardware tests normally run locally on real hardware. They can document expected compile behavior and intended Serial output, but they cannot be fully validated in CI because the relevant sensors, actuators, signal levels, and timing behavior depend on the physical build.

## Related documentation

- [`../../HARDWARE.md`](../../HARDWARE.md) for wiring and pin map
- [`../../SPEC.md`](../../SPEC.md) for functional requirements
- [`../../ROADMAP.md`](../../ROADMAP.md) for validation tracking
- [`../../libraries.txt`](../../libraries.txt) for required libraries

## Compile checks

Run `scripts/setup-arduino` once per local machine before compile checks. All
AutoTerra worktrees reuse the same shared Arduino CLI toolchain. Normal compile
checks should not download, install, or update Arduino cores or libraries.

Root/default production compile:

- Windows: `.\scripts\check-arduino.ps1`
- Linux/macOS: `./scripts/check-arduino.sh`

The default sketch is `sketches/alpha/AutoTerraController`.

Hardware test compile:

- Windows PowerShell:
  - `$env:SKETCH = "sketches/hardware-tests/01_i2c-bus-scan"`
  - `.\scripts\check-arduino.ps1`
- Linux/macOS: `SKETCH=sketches/hardware-tests/01_i2c-bus-scan ./scripts/check-arduino.sh`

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

1. `01_i2c-bus-scan`
2. `02_rtc-ds3231-at24c32`
3. `03_fan-pwm-tach`
4. `04_fan-pwm-calibration`
5. `05_fan-pwm-frequency-ab`
6. `06_sht45`
7. `07_ntc-water-temp`
8. `08_liquid-sensor`
9. `09_tcs34725`
10. `10_pump-relay`
11. `11_ir-output`
12. `12_ha-tcs-i2c-longrun`

## Long-running hardware diagnostics

Hardware Test 12 reuses the proven HA/MQTT/OTA transport while remaining outside
the cumulative system-test line.

| Test | Entity count | Purpose |
|---|---:|---|
| `12_ha-tcs-i2c-longrun` | 25 | Long-running TCS34725 RGBC, interrupt, stale, I2C error, recovery, network-disconnect, and watchdog-phase diagnostics without RTC, IR, schedules, pump, fan, or other sensor logic |

## General rules

- Keep tests small.
- Cover one hardware topic per test.
- Print clear Serial output.
- Publish the sketch filename and revision as a Home Assistant sensor at boot
  and after MQTT reconnect so the uploaded test build remains identifiable.
- Document wiring before uploading a test sketch.
- Never test mains wiring from a sketch without a safe physical setup.
- Production firmware must not depend on test-only code.
- Findings from tests should be copied back into `ROADMAP.md`, `HARDWARE.md`, `SPEC.md`, or `DECISIONS.md` when they change requirements or validate open assumptions.
