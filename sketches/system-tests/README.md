# System tests

Cumulative WiFi, MQTT, OTA, Home Assistant, sensor, actuator, persistence, and
safety integration sketches for AutoTerra live here. Each numbered stage keeps
the complete behavior of the accepted previous stage.

## Related documentation

- [Sketch overview](../README.md)
- [Hardware wiring](../../HARDWARE.md)
- [Requirements](../../SPEC.md)
- [Roadmap](../../ROADMAP.md)
- [Libraries](../../libraries.txt)

## Compile checks

Run the repository setup script once per machine. Compile a system test by
setting SKETCH to its complete numbered folder path, then run the normal check
script. The generated OTA binary is stored below the matching .build directory.
## Staged Home Assistant integration tests

These tests build on each other and should be created one stage at a time. Do
not start the next stage until the previous sketch has been validated on the
real hardware and any findings have been copied into the next sketch.

1. `01_ha-ota-uptime` - ArduinoOTA, `Credentials.h`, MQTT, Home Assistant discovery, and uptime.
2. `02_ha-water-tcs` - water level + TCS34725 values in Home Assistant.
3. `03_ha-rtc-alarm` - DS3231 connection and a 30-second D2 alarm interrupt in Home Assistant.
4. `04_ha-ntp-rtc-alarms` - robust NTP/RTC/TCS base with offline 07:00 / 15:00 alarms; revision 4r1 awaits revalidation.
5. `05_ha-rtc-ir-toggle` - NEC lamp toggle at 07:00 / 15:00 with expected state in Home Assistant.
6. `06_ha-lamp-tcs-verification` - TCS verification of alarm-driven lamp state.
7. `07_ha-sht45-integration` - SHT45 air temperature, humidity, availability, and measurement status.
8. `08_ha-ntc-water-temperature` - A0 NTC water temperature, plausibility, availability, and status.
9. `09_ha-fan-manual` - HA manual D6 fan output plus separate D9/D10 RPM monitoring and fault reporting.
10. `10_ha-fan-auto-control` - SHT45-driven AUTO curves, manual mode, minimum PWM, and sensor-failure fallback.
11. `11_ha-eeprom-persistence` - AT24C32 config/runtime blobs, restart recovery, and HA-controlled persistence tests.
12. 12_ha-pump-safety - revision 12r9 smart-switch button pulses, feedback latency, load context, and full subsystem diagnostics.
13. `13_ha-light-runtime` - complete manual IR command map, buffered sending, spacing, and diagnostics.
14. `14_ha-light-fade` - RGBW state model, relative-channel behavior, and local fades.
15. `15_ha-light-modes` - MANUAL, STANDALONE, HA_SCHEDULE, and manual override behavior.
16. `16_ha-tcs-rgbw-calibration` - cumulative Test 15 runtime plus autonomous dual-exposure RGBW/TCS data collection with HA-timestamped measurement entities.
17. `17_ha-local-schedule-monitor` - reduced offline-capable dual-alarm light schedule plus essential sensor and I2C monitoring.
18. `18_ha-light-recovery` - persistent User Preset model, fade restart recovery, and time fallback.
19. `19_ha-tcs-rgbw-model-challenge` - active holdout validation of the local TCS/RGBW forward model.
20. `20_ha-light-model-observer` - planned shadow-only model observer on the accepted Test-18 runtime.
21. `21_ha-pump-safety-runtime` - local PumpSafety using 200/600 ms smart-switch pulses and HA actual-state feedback.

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
- Test 10 `10_ha-fan-auto-control` is accepted after SHT45-driven AUTO behavior,
  MANUAL/AUTO mode switching, fixed fan curves, 10% minimum PWM, 50% SHT45
  fallback, recovery, and continued previous functions passed on hardware.
- Test 11 `11_ha-eeprom-persistence` is accepted after EEPROM availability,
  config restore, boot count, reload/defaults, MQTT republish, OTA reachability,
  and continued previous functions passed on hardware.
- Historical Test 12r2 was accepted for the former pump-safety hardware and its
  generalized noncritical UNKNOWN handling. Revision 12r9 completely replaces
  that cumulative sketch for the changed relay, snubber, outlet, and pump setup;
  its 57-entity smart-switch pulse/load diagnostic now requires fresh hardware validation.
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
- Test 15 `15_ha-light-modes` is accepted after persistent MANUAL, STANDALONE, and
  HA_SCHEDULE modes, configurable DS3231 events, static and dynamic targets,
  manual override, reconnect behavior, and retained Test 14 functions passed
  on hardware.
- Test 16 `16_ha-tcs-rgbw-calibration` revision 16r11 exposes exactly 36 entities:
  controls, runner state, separate target and dual-exposure RGBC values, Lux,
  Sketch Identity, and a monotonic Measurement Sequence published last.
- Current gate: validate reduced Test 17 `17_ha-local-schedule-monitor` with
  offline RTC scheduling, exactly 25 entities, immediate v3 persistence, per-device
  I2C diagnostics, power-probe fallback, MQTT recovery, and OTA reachability.
- Independent model gate: Test 19 revision 19r5 `19_ha-tcs-rgbw-model-challenge` compiles
  with 59 entities and awaits the 160-point hardware challenge. Test 20 remains
  blocked until Tests 18 and 19 are accepted.


- Pump actuator gate: unloaded/loaded cycles and energized load changes are accepted as the completed interference-source diagnosis. Validate Test 12r9 pulse widths, full 30-second observations, three-second NTC/RPM blanking, 60-second auto-OFF, three-hour stability, MQTT, and OTA OFF. Then validate Test 21r1 safety causes, lockout, persistence,
  maintenance override, feedback loss, and the 20-correction bound.
- Tests 13r5, 14r3, 15r2, 16r11, and 19r5 intentionally keep D11 LOW. Future
  cumulative tests must use the accepted Test-21 actuator abstraction or remain
  pump-passive.

All captured lamp commands use NEC address `0x04` and repeats `0`. The full
command table is documented in the Test 13 README.

### ArduinoHA entity capacity

ArduinoHA 2.1.0 registers at most 24 entities by default. Additional entity
objects are silently ignored. Each new staged test must count all ArduinoHA
entity objects and pass an explicit capacity to `HAMqtt` when the count exceeds
the default.

| Test | Entity count | Capacity handling |
|---|---:|---|
| `01_ha-ota-uptime` | 1 | Default 24 |
| `02_ha-water-tcs` | 13 | Default 24 |
| `03_ha-rtc-alarm` | 13 | Default 24 |
| `04_ha-ntp-rtc-alarms` | 23 | Explicit 23 |
| `05_ha-rtc-ir-toggle` | 16 | Default 24 |
| `06_ha-lamp-tcs-verification` | 17 | Default 24 |
| `07_ha-sht45-integration` | 22 | Default 24 |
| `08_ha-ntc-water-temperature` | 27 | Explicit 27 |
| `09_ha-fan-manual` | 33 | Explicit 33 |
| `10_ha-fan-auto-control` | 38 | Explicit 38 |
| `11_ha-eeprom-persistence` | 46 | Explicit 46 |
| 12_ha-pump-safety | 57 | Explicit 57; smart-switch pulse, feedback-latency, load, and subsystem diagnostics |
| 13_ha-light-runtime | 47 | Explicit 47; obsolete pump entities removed and D11 LOW |
| 14_ha-light-fade | 58 | Explicit 58; compatibility revision keeps D11 LOW |
| 15_ha-light-modes | 64 | Explicit 64; compatibility revision keeps D11 LOW |
| `16_ha-tcs-rgbw-calibration` | 36 | Explicit 36; separate calibration fields, eight 60-second monitoring values, and Measurement Sequence commit marker |
| `17_ha-local-schedule-monitor` | 25 | Explicit 25; separate reduced monitoring and local-schedule device |
| `18_ha-light-recovery` | TBD | Must be counted when the reserved test is implemented |
| `19_ha-tcs-rgbw-model-challenge` | 59 | Explicit 59; Test-16 interface plus 23 context/model diagnostics |
| `20_ha-light-model-observer` | Test 18 + 17 | Planned only after Tests 18 and 19 are accepted |
| `21_ha-pump-safety-runtime` | 54 | Explicit 54; local PumpSafety and smart-switch feedback |

## Test 16 calibration

`16_ha-tcs-rgbw-calibration` is cumulative Test 16 and starts from the complete
accepted Test 15 implementation. Water, SHT45, NTC, fan, D11-safe compatibility, EEPROM, RTC,
I2C recovery, schedules, WiFi/MQTT, watchdog, and OTA behavior remain active.
While calibration is armed, only competing Test 15 light schedules, fades, and
manual IR transport pause so the runner owns the lamp and TCS acquisition.

The test publishes as the separate HA device
`autoterra_tcs_rgbw_calibration`; it does not reuse the cumulative test
device's unique ID. The old Test 15 objects remain internal and unregistered.
Revision 16r11 registers 36 focused entities and publishes each accepted
measurement as separate HA state updates; `Calibration Measurement Sequence` is
published last as the join/commit marker. Eight independent monitoring entities
add live 154 ms RGBC plus air temperature, humidity, water temperature, and water
level every 60 seconds. They use HA timestamps and never advance Measurement
Sequence. No packed Sample Record entity or firmware timestamp is used.

The results decide whether full RGBW inference is practical; they do not change
the accepted v1 Clear-channel on/off requirement by themselves. Persistent
User Presets, fade recovery, and time fallback move to cumulative Test 18.

## Tests 19 and 20: RGBW model validation

`19_ha-tcs-rgbw-model-challenge` consumes the generated quadratic forward
model from `analysis/tcs-rgbw-model` and validates it against 160 holdout points
per complete run. Expected-state verification is primary; the full 11^4 RGBW
search is diagnostic, compares squared residuals, and runs in 50 ms loop slices.
The phase order and target order vary deterministically, while physical-OFF
baselines are refreshed every eight targets and after discrete room/window/roller
context changes. Context freshness stays nonblocking. Model results never issue
corrective target commands.

Test 19 retains the 36 focused Test-16 entities and adds exactly 23 model/context
entities for a total capacity of 59. The current generated model was trained from
2388 usable points across six independent Test-16 runs. Hardware acceptance
requires zero false MATCH results for deterministic wrong candidates and the
accuracy/coverage gates in the Test-19 README.

`20_ha-light-model-observer` remains deliberately unimplemented until the
reserved Test 18 runtime exists and Test 19 passes. It will add exactly 17
shadow-only entities to Test 18, observe static presets, relative changes, and
fade endpoints, keep dynamic programs unsupported, and never correct the lamp.
The latest confirmed physical-OFF baseline will age from FRESH through AGED to
STALE; stale baseline prevents blind estimates rather than inventing certainty.

The entity count and constructor capacity must be reviewed whenever a later
stage adds or removes entities.
