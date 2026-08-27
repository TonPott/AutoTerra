# ROADMAP.md – AutoTerra implementation roadmap

## Purpose

This document tracks open tasks, validation work, implementation phases, known risks, and deferred decisions for AutoTerra.

It does not redefine current requirements. The target behavior remains documented in `SPEC.md`, `MODULES.md`, `entity-model.md`, `HA_DASHBOARD.md`, `HA_AUTOMATIONS.md`, and `libraries.txt`.

## Documentation phase

- Keep `SPEC.md`, `MODULES.md`, and `entity-model.md` as current target-state documents.
- Keep `AGENTS.md` as Codex working rules.
- Keep `README.md` as the project overview and documentation map.
- Keep `DECISIONS.md` as the accepted design rationale and design history.
- Avoid scattering TODOs inside requirement documents when a task belongs in `ROADMAP.md`.
- Move validation tasks, open implementation work, known risks, and deferred decisions into this document unless the uncertainty is itself part of the requirement.

## Pre-implementation validation tasks

- Verify ArduinoHA text-like sensor behavior is already completed successfully, but keep the result documented as an accepted premise.
- Confirm that fan PWM driver inversion is handled only inside `FanControl`.
- Use the first `sketches/hardware-tests/03_fan-pwm-tach` sketch to validate wiring, driver inversion, and tach reading with `analogWrite()` only.
- Use the separate `sketches/hardware-tests/04_fan-pwm-calibration` sketch to collect minimum startup, minimum stable running, and 5%-step `analogWrite()` RPM data.
- Use the separate `sketches/hardware-tests/05_fan-pwm-frequency-ab` sketch to compare Arduino `analogWrite()` with approximately 25 kHz PWM when the local D6 timer setup is safe.
- Validate that the selected ArduinoHA entity types work as expected for fan, select, number, binary sensor, button, switch, and text-like sensor output.
- Validate integrated RTC scheduling behavior around RTClib alarms after `RtcClock` is implemented.
- Confirm the final pin map against the real hardware layout before firmware implementation.
- Verify whether normal light verification should run with the TCS34725 LED off, on, or in a controlled measurement sequence.
- Validate TCS34725 active-LOW data-ready interrupts on A7 and confirm the HA interrupt counter advances during the combined sensor test.
- Keep D8 reserved for optional DS3231 32kHz diagnostics; v1 availability checks use checked I2C communication and do not attach a 32kHz interrupt.
- Confirm that no connected module exposes Nano 33 IoT pins to 5 V logic levels.
- Revisit `NTC_Thermistor` version selection when version 2.1.1 or later is available through Arduino Library Manager.
- Keep the validated `Credentials.example.h` aligned with fields actually required by the implemented connectivity layer.

## Firmware implementation phases

- Phase 1: compileable project skeleton under `sketches/alpha/AutoTerraController/`.
- Phase 2: infrastructure modules: Debug, Config, Types, TimeSync, Persistence.
- Phase 3: sensor modules: SHT45, NTC, LiquidSensor, TCS34725.
- Phase 4: actuator modules: IRControl, Fade, LightRuntime, FanControl, PumpSafety.
- Phase 5: HomeAssistantBridge entities and command handling.
- Phase 6: fault handling, fallback behavior, reconnect republishing.
- Phase 7: integration testing and dashboard/automation refinement.

Open implementation tasks:

- Implement User Preset RGBW editor entities.
- Persist the User Preset RGBW table in the config blob.
- Ensure schedule and fade logic resolve User Presets through the stored RGBW model.
- Continue persistent User Presets, fade restart recovery, and time fallback in planned System Test 18; Test 17 is the reduced local-schedule monitor.
- Reproduce the TCS/RGBW model through `analysis/tcs-rgbw-model`, then validate it with System Test 19 before making any production estimator decision.
- Keep System Test 20 blocked until Test 18 exists and Test 19 passes; Test 20 is a shadow-only observer and must never send corrective IR.

## Hardware validation tasks

- Manual hardware validation sketches and test documentation live under [`sketches/hardware-tests/`](sketches/hardware-tests/README.md).
- Integrate the v1 fan PWM-to-RPM calibration table from the accepted `analogWrite()` results.
- Test fan tach readings with separate external 10 kΩ pull-ups to 3.3 V.
- Evaluate the 6-hour stabilization rule with the real water surface behavior during production firmware validation.
- Test the immediate pump cutoff at the `without liquid` level during production firmware validation.
- The Test 12r2 pump transition correction is validated for transitions between
  noncritical levels: brief signal-present UNKNOWN retains the previous
  confirmation, persistent unclassified signal stops normal operation after
  about 6 s, and NO_LIQUID plus complete signal loss stop it immediately.
- Complete the changed pump-hardware gate with System Test 12r9: unloaded/loaded cycles and energized load-connect/load-disconnect trials are accepted as the completed interference-source diagnosis. Validate the remaining three-hour sensor run, MQTT recovery, OTA-forced OFF, full 30-second observations, and three-second NTC/RPM blanking. Correlate resets and subsystem counters with the EEPROM event marker at 0x0200.
- Test the TCS34725 Clear-channel light on/off detection in the actual room.
- Validate normalized TCS R/G/B shares and approximate CIE 1931 x/y across
  representative daylight, room light, and terrarium lamp states.
- Defer Delta-E and Duv until the CIE values and a reference calibration flow
  have been validated.
- Use the documented 8.2 kΩ / B3950 / 10K / 25 °C parameters for production `WaterTempNtc` unless later calibration, noise, or drift evidence requires adjustment.
- Evaluate analog reference strategy only if NTC readings show unacceptable noise or drift.
- Run the SHT45 hardware test to validate basic measurement, the `0x44` I2C address, and read-error reporting before implementing the production sensor module.
- Keep SHT45 threshold and warning behavior in firmware/Home Assistant logic; do not treat SHT45 as having SHT31-style hardware alert registers.
- Leave SHT45 heater behavior as an optional later evaluation topic and do not mark it validated until real hardware results are documented.
- Confirm relay module wiring and mains safety outside firmware scope.
- Revalidate Test 7 fault recovery on hardware: boot and reconnect with SHT45,
  TCS34725, and DS3231 absent in turn; verify entity expiry, NTP/alarm recovery,
  watchdog restart, and OTA access during the recurring startup grace window.
- Validate System Test 17 with WiFi and MQTT absent: EEPROM config and both
  date-specific DS3231 alarms must start within 20 seconds, while later reconnects
  only republish HA state and never repeat IR commands.
- Validate Test 17 power-state discovery through both the TCS direction path and
  the deterministic POWER-SUN fallback, including OFF as the requested target.
- Revalidate System Test 19r4 across alternating ROOM_ON/ROOM_OFF order and
  permuted targets. Require 160 contiguous commits, checkpoint/context
  rebaselines without duplicate targets, zero negative-candidate false MATCH
  results, and the documented estimate coverage/accuracy gates.
- Treat optional HA room/outside/window/roller context as confidence metadata
  only; disconnecting HA must not change local model output or lamp control.

## Validated findings

- Confirmed from Arduino SAMD 1.8.14 variant metadata that Nano 33 IoT D7 is `EXTERNAL_INT_NONE`, while unused A7 maps to `EXTERNAL_INT_3`; TCS34725 INT therefore moves from D7 to A7. The sketch checks `g_APinDescription[pin].ulExtInt` directly because SAMD `digitalPinToInterrupt(P)` is only an identity macro.

- Confirmed the initially observed TCS34725 always-on LED state was not
  reproducible; with the module control pin on D4 and D4 LOW, the LED remains
  off as intended.
- Manual HA OTA uptime test completed successfully.
- Confirmed Home Assistant MQTT discovery for the AutoTerra test device and uptime sensor, including regular uptime updates.
- Confirmed the expected device and uptime messages are visible in MQTT Explorer.
- Confirmed ArduinoOTA upload to the Nano 33 IoT works with the non-blocking WiFi/MQTT uptime sketch.
- Test 1 is accepted as the base for the staged water-level and TCS34725 Home Assistant test.
- Test 2 is accepted after hardware validation of plausible water/TCS values and
  the A7 data-ready interrupt. The interrupt counter remains in Test 2 only.
- Confirmed from Arduino SAMD 1.8.14 variant metadata that D2 maps to PB10 /
  EXTERNAL_INT_10 and is suitable for the staged DS3231 Alarm1 interrupt test.
- Test 3 is accepted after the 30-second Alarm1 interrupt appeared correctly in
  Home Assistant while all earlier sensor functions remained operational.
- The historical Test 4 revision was accepted after long-running validation of
  NTP/RTC time, both daily alarms, day-boundary scheduling, water/TCS updates,
  reconnect recovery, and OTA. R/G/B totalled about 99.2 percent and CIE x/y
  responded to light-color changes.
- Test 4r1 replaces its RTC, TCS, I2C, MQTT, and watchdog foundation while
  retaining the historical interface. It requires renewed hardware validation:
  offline alarms, invalid-time NTP recovery, separate and shared I2C faults,
  saturation publication, stale expiry, MQTT hard recovery, and OTA must pass
  before 4r1 is accepted as a robust base.
- Test 5 is accepted after both scheduled NEC toggle commands changed the
  expected Home Assistant state and the physical lamp correctly. Controller
  restart did not alter the lamp, water/TCS updates and daily alarm rearming
  continued, OTA stayed reachable, and Serial remained optional.
- Test 6 is accepted after both scheduled lamp transitions were verified by
  the TCS34725. Expected state, actual state, and the physically observed lamp
  state agreed for both ON and OFF using the initial verification threshold.
- Manual SHT45 product-function validation completed successfully before the
  combined Home Assistant test. The integrated Test 7 will validate scheduling,
  fault reporting, MQTT republishing, and coexistence with the existing
  water/TCS/RTC/IR path.
- Test 7 nominal SHT45 measurements are accepted as plausible and its
  availability/status entities recover after reconnect. Live disconnect fault
  injection exposed stale SHT/TCS measurements, missing TCS runtime liveness,
  unchecked RTC reads producing 00:00, and a possible shared-I2C loop stall.
  The recovery and expiry corrections are implemented and await hardware
  revalidation.
- The pre-recovery Test 7 build later lost MQTT and OTA service while WiFi
  remained associated, consistent with a blocked main loop. A subsequent OTA
  transfer reached the flash-apply phase but failed. Review found that Test 7
  revision 7r1 re-enabled the watchdog immediately before ArduinoOTA
  `InternalStorage.apply()` disabled interrupts for the flash copy. Revision
  7r2 keeps the watchdog disabled until the successful OTA reset.
- Test 7r2 fault injection produced a non-reproducible RTC interrupt without an
  alarm flag after MQTT restart and reproducibly after RTC reconnect. Repeated
  I2C disconnects could also leave all three I2C modules unavailable until
  controller restart. Revision 7r3 detaches D2 while alarms are configured,
  ignores no-flag interrupts as diagnostics, and restarts the complete Wire bus
  after 15 seconds of simultaneous module unavailability.
- Test 7 revision 7r3 is accepted after the RTC status remained correct and the
  complete I2C path recovered during subsequent hardware tests. Test 8 now adds
  the already standalone-validated A0 NTC to the combined HA sketch.
- ArduinoHA 2.1.0 defaults to 24 registered entities. Test 8 contains 27; the
  initial build therefore exposed only Celsius and Fahrenheit from the five new
  NTC entities. Revision 8r2 explicitly allocates 27 slots. Hardware testing
  showed that a temporary internal-pull-up cannot reliably diagnose a completely
  floating A0 through the standard Arduino ADC API. Revision 8r3 removes that
  diagnostic and relies on the production topology: the fixed 8.2 kOhm upper
  divider resistor remains permanently installed, so a disconnected NTC drives
  A0 to the detectable upper rail.
- Test 8 revision 8r3 is accepted after normal measurements, open-NTC fault and
  status reporting, delayed numeric expiry, and continued combined operation
  behaved as expected.
- Test 9 revision 9r2 is accepted after manual shared fan PWM, independent D9/D10
  RPM, calibrated low-PWM fault suppression, reconnect state, OTA reachability,
  and continued Test 8 operation passed on hardware.
- Test 10 revision 10r1 is accepted after SHT45-driven AUTO behavior,
  MANUAL/AUTO mode switching, fixed fan curves, 10% minimum PWM, 50% AUTO
  fallback, fallback recovery, and continued previous functions passed on
  hardware.
- Test 11 `11_ha-eeprom-persistence` is accepted after EEPROM availability,
  config restore, boot count, reload/defaults, MQTT republish, OTA reachability,
  and continued previous functions passed on hardware.
- Historical Test 12r2 is accepted only for the former relay/pump setup and
  production pump-safety state-machine findings. The relay module, RC snubber,
  outlet, and load setup have changed. Test 12r9 carries forward the accepted
  unloaded, loaded, and energized plug-change interference diagnosis; its
  three-hour stability, MQTT, OTA, timing, and measurement-blanking checks remain open.
- Test 13 is accepted after all 32 NEC commands, 16-entry FIFO
  ordering and overflow, 200 ms spacing, RGBW step boundaries, P1-P4 and factory
  presets, dynamic-program pause/resume, TCS power-toggle direction detection,
  MQTT republish without retransmission, OTA reachability, 51-entity cleanup,
  IR-only verification status, and continued Test 12 behavior passed on
  hardware. Expected state remains schedule-owned; manual IR only resolves
  actual state.
- Test 14 is accepted after static RGBW synchronization, single- and
  multi-channel local fades, 200 ms transport-limited duration extension,
  terminal all-zero POWER, OFF-to-fade resume, cancellation, MQTT outage and
  reconnect, OTA reachability, nearest-step preset behavior, generalized pump
  UNKNOWN transitions, and retained Test 13 behavior passed on hardware.
- Test 15 is accepted after persistent MANUAL, STANDALONE, and HA_SCHEDULE
  modes, DS3231 day/night events including day boundaries, static fades, direct
  dynamic presets, manual override, MQTT reconnect, OTA reachability, and
  retained Test 14 behavior passed on hardware.
- The PT2413 distinguishes Power OFF from RGBW `0,0,0,0`: Power OFF ignores all
  tested commands except SUN, while RGBW zero remains command-responsive and a
  power toggle from that state sets all channels to step 10. TCS direction
  verification detected green, blue, and white at step 1, but red at step 2.
- Manual I2C bus scan completed successfully.
- Confirmed external I2C addresses:
  - `0x29` TCS34725 color/light sensor
  - `0x44` SHT45 / SHT4x air temperature and humidity sensor
  - `0x57` AT24C32 EEPROM
  - `0x68` DS3231 RTC
- Observed expected onboard Nano 33 IoT I2C addresses:
  - `0x60` likely ATECC608A secure element
  - `0x6A` likely LSM6DS3 IMU
- I2C voltage-safety validation remains separate from the successful bus scan unless SDA/SCL levels are measured directly.
- Manual fan PWM/tach `analogWrite()` bring-up completed successfully.
- Confirmed D6 inverting fan PWM control behavior, separate D9/D10 tach interrupt readings, and plausible RPM measurements for both Noctua NF-A4x20 5V PWM fans.
- Observed effective 0% stopping both fans after spin-down and effective 100% producing approximately 4,860-5,040 RPM across the two fans in the initial run.
- Combined HA Test 9 showed fan 1 starts around 6-7% effective PWM and fan 2 around 8-9%; revision 9r2 treats fan 1 below 7% and fan 2 below 9% as expected low-PWM no-run zones, not hardware faults. RPM remains a valid 0 rpm measurement while commanded off.
- Manual fan PWM calibration `analogWrite()` run completed successfully.
- Observed analogWrite-based minimum startup for both fans at 10% effective PWM; fan 1 alone started at 8%, fan 2 did not.
- Observed analogWrite-based minimum stable running for both fans at 8% effective PWM after spin-up; fan 1 alone kept running at 5%, fan 2 did not.
- Collected 5%-step analogWrite-based RPM data from 0% through 100%; this data is documented in `sketches/hardware-tests/04_fan-pwm-calibration/README.md`.
- Manual fan PWM frequency A/B test completed successfully in both `analogWrite()` and local approximately 25 kHz TCC0 modes.
- Observed approximately 25 kHz mode producing lower RPM than `analogWrite()` through much of the low-to-mid range, similar RPM at 75%, and slightly higher RPM at 100% in the A/B run.
- Observed no audible difference in sound profile or volume between `analogWrite()` and approximately 25 kHz PWM during the A/B test.
- v1 decision: `analogWrite()`-based fan PWM is accepted.
- Custom approximately 25 kHz fan PWM remains a future option only if noise or compatibility problems appear.
- Manual DS3231 + AT24C32 test completed successfully.
- Confirmed DS3231 RTC time readout, RTClib Alarm1 setup, Alarm1 flag reporting, D2 INT/SQW active-LOW alarm behavior, and D2 returning HIGH after clearing and disabling Alarm1.
- Confirmed AT24C32 EEPROM write/read verification at test offset `0x0F00`.
- Observed D8 32kHz prepared input as HIGH during the test; 32kHz pulse counting was intentionally not performed.
- Manual NTC water temperature test completed successfully.
- Confirmed A0 reading behavior with the documented 3.3 V -> 8.2 kΩ fixed resistor -> A0 -> B3950 10K NTC -> GND divider.
- Observed raw ADC values away from both rails, approximately `538` initially and approximately `469` after warming the NTC.
- Confirmed that warming the NTC lowered raw ADC and diagnostic resistance while increasing reported temperature.
- Confirmed NTC_Thermistor-based temperature output with Celsius, Fahrenheit, and Kelvin values.

## Home Assistant validation tasks

- Validate MQTT discovery behavior for all planned ArduinoHA entities.
- Validate fan, select, number, binary sensor, button, and switch entities in the target Home Assistant installation.
- Validate text-like status output through a sensor entity remains reliable after integration.
- Validate state republishing after MQTT reconnect.
- Validate that module availability and fault entities behave clearly in the dashboard.
- Validate the pump sensor-unavailable warning near the maintenance pump control before allowing manual override workflows.
- Validate the Home Assistant workflow for selecting, editing, and saving User Preset 1-4 RGBW values.
- Defer final Lovelace dashboard and automation YAML until entity names and types are stable.

## Known technical risks

- Custom approximately 25 kHz fan PWM would require low-level timer configuration and TCC0 ownership if revisited.
- TCS34725 on/off detection may be unreliable due to daylight and room lighting.
- The SAMD Wire implementation has no transaction timeout. Live I2C disconnects
  can hold SDA/SCL or stall a transaction; bus recovery, entity expiry, and the
  watchdog reduce the impact but do not make I2C hot-plugging supported.
- Water level signal may fluctuate because of pump-induced waves.
- EEPROM is not continuously read during runtime; RAM is the source of truth after boot.
- `NTC_Thermistor` version selection may need revisiting.
- Production RTC scheduling still needs integrated validation even though the standalone RTClib Alarm1 / D2 behavior passed.
- ArduinoHA entity behavior may differ between simple proof-of-concept tests and the fully integrated device.
- Pump safety depends on correct external relay wiring, enclosure, isolation, and mains handling, which firmware cannot guarantee.
- Pump relay switching can reset or disturb the controller through contact arcing, conducted/radiated EMI, supply disturbance, or an unsuitable relay/snubber installation. Test 12r9 must separate relay-edge effects from physical load-connect and load-disconnect effects before production hardware is accepted.

## Deferred decisions

- Whether approximately 25 kHz fan PWM should be revisited if noise or compatibility problems appear.
- Exact SAMD21 timer configuration and TCC0 ownership strategy if approximately 25 kHz fan PWM is adopted later.
- Final production fan PWM-to-RPM table integration from the accepted `analogWrite()` calibration data.
- Confirm the shortest reliable lamp command spacing before carrying the Test 13 value into production IRControl.
- Keep ArduinoHA 2.1.0 HASelect option strings below 256 bytes because its parser iterates the string with an 8-bit index.
- Exact Home Assistant UI layout after entities are implemented and visible.
- Exact RTC alarm reconciliation behavior after `RtcClock` integration.
- Production timezone source and representation for automatic summer/winter
  handling on Arduino Nano 33 IoT; Test 4 intentionally uses fixed UTC+02:00.
- Final credentials example structure when WiFi and MQTT code is introduced.

## Out of scope for v1

- Custom MQTT payload architecture.
- Test 16r10 has collected 2388 usable baseline-corrected points across six
  independent runs for the first local quadratic forward model. Validate that
  model with Test 19 holdout data before accepting any RGBW estimator behavior.
- Keep the v1 Clear-channel on/off requirement unchanged until Test 19 and the
  later Test-20 observer establish adequate false-match, confidence, and
  cross-condition behavior.
- Automatic fan restart attempts.
- NeoPixel alert display.
- AVR or Arduino Mega compatibility.
- Persisting one-off manual light commands.
- Persisting pump maintenance/sensor-failure override.
- EEPROM CRC validation.

## Pump smart-switch validation gate

- Validate the remaining System Test 12r9 gate with 200 ms OFF and 600 ms ON scope measurements, feedback reassertion after five seconds, at least 20 seconds settling between opposite states, full 30-second subsystem observations, three-second NTC/RPM blanking, 60-second automatic OFF, three-hour stability, MQTT recovery, and OTA OFF. The unloaded/loaded pairs and energized load-context changes are already accepted as the completed interference-source diagnosis.
- Validate System Test 21r1 for NO_LIQUID, complete signal loss, six-second
  unclassified grace, 20-second lockout, no automatic restart, v3 persistence,
  volatile maintenance override, missing-feedback warning, and a maximum of 20
  corrective OFF pulses.
- Reassess false fan tach pulses after final physical separation of relay,
  smart switch, pump/snubber mains wiring, and low-voltage electronics.
- Decide how final hardware handles the smart switch retaining ON while the
  Arduino is unpowered.
- Keep Tests 13r5, 14r3, 15r2, 16r11, and 19r5 D11-passive. Future cumulative
  tests either integrate the accepted Test-21 actuator or stay passive.