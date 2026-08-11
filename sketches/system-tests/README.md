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
12. `12_ha-pump-safety` - D11 relay command, local water-level cutoff, 20 s lockout, and non-persistent maintenance override.
13. `13_ha-light-runtime` - complete manual IR command map, buffered sending, spacing, and diagnostics.
14. `14_ha-light-fade` - RGBW state model, relative-channel behavior, and local fades.
15. `15_ha-light-modes` - MANUAL, STANDALONE, HA_SCHEDULE, and manual override behavior.
16. `16_ha-tcs-rgbw-calibration` - cumulative Test 15 runtime plus autonomous dual-exposure RGBW/TCS data collection.
17. `17_ha-local-schedule-monitor` - reduced offline-capable dual-alarm light schedule plus essential sensor and I2C monitoring.
18. `18_ha-light-recovery` - persistent User Preset model, fade restart recovery, and time fallback.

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
- Test 12 `12_ha-pump-safety` is accepted after safe boot gating, persisted normal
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
- Test 15 `15_ha-light-modes` is accepted after persistent MANUAL, STANDALONE, and
  HA_SCHEDULE modes, configurable DS3231 events, static and dynamic targets,
  manual override, reconnect behavior, and retained Test 14 functions passed
  on hardware.
- Test 16 `16_ha-tcs-rgbw-calibration` now exposes exactly 12 entities: ten
  calibration controls/data entities, Lux, and Sketch Identity.
- Current gate: validate reduced Test 17 `17_ha-local-schedule-monitor` with
  offline RTC scheduling, exactly 25 entities, immediate v3 persistence, per-device
  I2C diagnostics, power-probe fallback, MQTT recovery, and OTA reachability.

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
| `12_ha-pump-safety` | 50 | Explicit 50 |
| `13_ha-light-runtime` | 51 | Explicit 51; removes six older test entities and adds seven IR entities |
| `14_ha-light-fade` | 62 | Explicit 62; adds eleven RGBW/fade test entities |
| `15_ha-light-modes` | 68 | Explicit 68; removes seven raw fade controls and adds thirteen schedule entities |
| `16_ha-tcs-rgbw-calibration` | 12 | Explicit 12; old Test 15 objects are constructed before HAMqtt and remain unregistered |
| `17_ha-local-schedule-monitor` | 25 | Explicit 25; separate reduced monitoring and local-schedule device |

## Test 16 calibration

`16_ha-tcs-rgbw-calibration` is cumulative Test 16 and starts from the complete
accepted Test 15 implementation. Water, SHT45, NTC, fan, pump, EEPROM, RTC,
I2C recovery, schedules, WiFi/MQTT, watchdog, and OTA behavior remain active.
While calibration is armed, only competing Test 15 light schedules, fades, and
manual IR transport pause so the runner owns the lamp and TCS acquisition.

The test publishes as the separate HA device
`autoterra_tcs_rgbw_calibration`; it does not reuse the cumulative test
device's unique ID. The old Test 15 objects remain internal and unregistered;
the previous Lux sensor and Sketch Identity are registered alongside the ten calibration entities.

The results decide whether full RGBW inference is practical; they do not change
the accepted v1 Clear-channel on/off requirement by themselves. Persistent
User Presets, fade recovery, and time fallback move to cumulative Test 18.

The entity count and constructor capacity must be reviewed whenever a later
stage adds or removes entities.

