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

## Staged Home Assistant integration tests

These tests build on each other and should be created one stage at a time. Do
not start the next stage until the previous sketch has been validated on the
real hardware and any findings have been copied into the next sketch.

1. `ha-ota-uptime` - ArduinoOTA, `Credentials.h`, MQTT, Home Assistant discovery, and uptime.
2. `ha-water-tcs` - water level + TCS34725 values in Home Assistant.
3. `ha-rtc-alarm` - DS3231 connection and a 30-second D2 alarm interrupt in Home Assistant.
4. `ha-ntp-rtc-alarms` - startup NTP sync and local 07:00 / 15:00 RTC alarms.
5. `ha-rtc-ir-toggle` - NEC lamp toggle at 07:00 / 15:00 with expected state in Home Assistant.
6. `ha-lamp-tcs-verification` - TCS verification of alarm-driven lamp state.
7. `ha-sht45-integration` - SHT45 air temperature, humidity, availability, and measurement status.
8. `ha-ntc-water-temperature` - A0 NTC water temperature, plausibility, availability, and status.
9. `ha-fan-manual` - HA manual D6 fan output plus separate D9/D10 RPM monitoring and fault reporting.
10. `ha-fan-auto-control` - SHT45-driven AUTO curves, manual mode, minimum PWM, and sensor-failure fallback.
11. `ha-eeprom-persistence` - AT24C32 config/runtime blobs, restart recovery, and HA-controlled persistence tests.
12. `ha-pump-safety` - D11 relay command, local water-level cutoff, 20 s lockout, and non-persistent maintenance override.
13. `ha-light-runtime` - complete manual IR command map, buffered sending, spacing, and diagnostics.
14. `ha-light-fade` - RGBW state model, relative-channel behavior, and local fades.
15. `ha-light-modes` - MANUAL, STANDALONE, HA_SCHEDULE, and manual override behavior.
16. `ha-tcs-rgbw-calibration` - cumulative Test 15 runtime plus autonomous dual-exposure RGBW/TCS data collection.
17. `ha-light-recovery` - persistent User Preset model, fade restart recovery, and time fallback.

Each light stage remains separate. Test 15 was started only after the Test 14
RGBW model, fade timing, terminal power handling, queue behavior, and retained
hardware functions had passed on the real lamp.

### Current gate and next step

- Test 7 revision `7r3` is accepted after MQTT, OTA, RTC interrupt filtering,
  repeated I2C disconnect recovery, and stale-entity behavior passed on hardware.
- Test 8 revision 8r3 is accepted with its permanently installed 8.2 kOhm
  upper divider resistor, NTC fault/status reporting, and delayed numeric expiry.
- Test 9 revision 9r2 is accepted after manual fan control, independent D9/D10
  RPM, low-PWM fault suppression below the measured startup thresholds,
  reconnect state, OTA reachability, and continued Test 8 operation passed on
  hardware.
- Test 10 `ha-fan-auto-control` is accepted after SHT45-driven AUTO behavior,
  MANUAL/AUTO mode switching, fixed fan curves, 10% minimum PWM, 50% SHT45
  fallback, recovery, and continued previous functions passed on hardware.
- Test 11 `ha-eeprom-persistence` is accepted after EEPROM availability,
  config restore, boot count, reload/defaults, MQTT republish, OTA reachability,
  and continued previous functions passed on hardware.
- Test 12 `ha-pump-safety` is accepted after safe boot gating, persisted normal
  maintenance enable, immediate no-liquid cutoff, the 20 s lockout, intentional
  non-persistent maintenance override, and continued previous behavior passed
  on hardware. Revision 12r2 is also accepted after bounded signal-present
  UNKNOWN transitions between noncritical levels retained pump operation while
  NO_LIQUID and complete signal loss still stopped it immediately.
- Test 13 is accepted after all 32 NEC commands, channel limits,
  presets, dynamic-program pause/resume, 16-entry FIFO ordering and overflow,
  TCS power-direction verification, MQTT republish without retransmission, OTA
  reachability, 51-entity cleanup, IR-only verification status, and continued
  Test 12 operation passed on hardware. Manual IR changes actual state only;
  expected state remains reserved for schedule actions.
- Test 14 is accepted after RGBW synchronization, local single-/multi-channel
  fades, terminal power-off, OFF-to-fade resume, duration extension,
  cancellation, MQTT outage/reconnect, OTA reachability, generalized pump
  UNKNOWN transitions, and continued Test 13 behavior passed on hardware.
- Test 15 `ha-light-modes` is accepted after persistent MANUAL, STANDALONE, and
  HA_SCHEDULE modes, configurable DS3231 events, static and dynamic targets,
  manual override, reconnect behavior, and retained Test 14 functions passed
  on hardware.
- Current gate: validate Test 16 `ha-tcs-rgbw-calibration` with all Test 15
  hardware functions retained, ten calibration entities plus Lux discovered, and
  stable WiFi/MQTT/OTA operation with every peripheral connected.

All captured lamp commands use NEC address `0x04` and repeats `0`. The full
command table is documented in the Test 13 README.

### ArduinoHA entity capacity

ArduinoHA 2.1.0 registers at most 24 entities by default. Additional entity
objects are silently ignored. Each new staged test must count all ArduinoHA
entity objects and pass an explicit capacity to `HAMqtt` when the count exceeds
the default.

| Test | Entity count | Capacity handling |
|---|---:|---|
| `ha-ota-uptime` | 1 | Default 24 |
| `ha-water-tcs` | 13 | Default 24 |
| `ha-rtc-alarm` | 13 | Default 24 |
| `ha-ntp-rtc-alarms` | 15 | Default 24 |
| `ha-rtc-ir-toggle` | 16 | Default 24 |
| `ha-lamp-tcs-verification` | 17 | Default 24 |
| `ha-sht45-integration` | 22 | Default 24 |
| `ha-ntc-water-temperature` | 27 | Explicit 27 |
| `ha-fan-manual` | 33 | Explicit 33 |
| `ha-fan-auto-control` | 38 | Explicit 38 |
| `ha-eeprom-persistence` | 46 | Explicit 46 |
| `ha-pump-safety` | 50 | Explicit 50 |
| `ha-light-runtime` | 51 | Explicit 51; removes six older test entities and adds seven IR entities |
| `ha-light-fade` | 62 | Explicit 62; adds eleven RGBW/fade test entities |
| `ha-light-modes` | 68 | Explicit 68; removes seven raw fade controls and adds thirteen schedule entities |
| `ha-tcs-rgbw-calibration` | 11 | Explicit 11; old Test 15 objects are constructed before HAMqtt and remain unregistered |

## Test 16 calibration

`ha-tcs-rgbw-calibration` is cumulative Test 16 and starts from the complete
accepted Test 15 implementation. Water, SHT45, NTC, fan, pump, EEPROM, RTC,
I2C recovery, schedules, WiFi/MQTT, watchdog, and OTA behavior remain active.
While calibration is armed, only competing Test 15 light schedules, fades, and
manual IR transport pause so the runner owns the lamp and TCS acquisition.

The test publishes as the separate HA device
`autoterra_tcs_rgbw_calibration`; it does not reuse the cumulative test
device's unique ID. The old Test 15 objects remain internal and unregistered;
the previous Lux sensor is registered alongside the ten calibration entities.

The results decide whether full RGBW inference is practical; they do not change
the accepted v1 Clear-channel on/off requirement by themselves. Persistent
User Presets, fade recovery, and time fallback move to cumulative Test 17.

The entity count and constructor capacity must be reviewed whenever a later
stage adds or removes entities.

## Isolated Home Assistant diagnostics

These sketches reuse the proven HA/MQTT/OTA base but intentionally stay outside
the cumulative staged test line.

| Test | Entity count | Purpose |
|---|---:|---|
| `ha-tcs-i2c-longrun` | 25 | Long-running TCS34725 RGBC, interrupt, stale, I2C error, recovery, network-disconnect, and watchdog-phase diagnostics without RTC, IR, schedules, pump, fan, or other sensor logic |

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
