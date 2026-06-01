# ROADMAP.md – AutoTerra implementation roadmap

## Purpose

This document tracks open tasks, validation work, implementation phases, known risks, and deferred decisions for AutoTerra.

It does not redefine current requirements. The target behavior remains documented in `SPEC.md`, `MODULES.md`, `HARDWARE.md`, `entity-model.md`, `HA_DASHBOARD.md`, `HA_AUTOMATIONS.md`, and `libraries.txt`.

## Document scope

- `ROADMAP.md` tracks open tasks, validation work still required, implementation phases, known risks, and deferred decisions.
- It is not the canonical place for detailed hardware test logs or raw measurement tables.
- Detailed test results belong in `hardware-tests/.../README.md`.
- Accepted design rationale belongs in `DECISIONS.md`.
- Current requirements belong in `SPEC.md`, `MODULES.md`, `HARDWARE.md`, `entity-model.md`, `HA_DASHBOARD.md`, `HA_AUTOMATIONS.md`, and `libraries.txt`.
- This file may include concise completed-test references only when they help explain remaining work.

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
- Use the first `hardware-tests/fan-pwm-tach` sketch to validate wiring, driver inversion, and tach reading with `analogWrite()` only.
- Use the separate `hardware-tests/fan-pwm-calibration` sketch to collect minimum startup, minimum stable running, and 5%-step `analogWrite()` RPM data.
- Use the separate `hardware-tests/fan-pwm-frequency-ab` sketch to compare Arduino `analogWrite()` with approximately 25 kHz PWM when the local D6 timer setup is safe.
- Validate that the selected ArduinoHA entity types work as expected for fan, select, number, binary sensor, button, switch, and text-like sensor output.
- Validate integrated RTC scheduling behavior around RTClib alarms after `RtcClock` is implemented.
- Confirm the final pin map against the real hardware layout before firmware implementation.
- Verify whether normal light verification should run with the TCS34725 LED off, on, or in a controlled measurement sequence.
- Verify TCS34725 INT behavior on D7 if future threshold or interrupt use is desired.
- Verify DS3231 32kHz output behavior on D8 before using it for timing or diagnostics.
- Confirm that no connected module exposes Nano 33 IoT pins to 5 V logic levels.
- Revisit `NTC_Thermistor` version selection when version 2.1.1 or later is available through Arduino Library Manager.
- Create `Credentials.example.h` together with the first WiFi/MQTT implementation.
- Ensure `Credentials.example.h` contains only credentials that are actually needed by the implemented connectivity layer.
- Do not guess credential fields before connectivity code exists.

## Firmware implementation phases

- Phase 1: compileable project skeleton under `sketches/AutoTerraController/`.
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

## Hardware validation tasks

- Manual hardware validation sketches and test documentation live under [`hardware-tests/`](hardware-tests/README.md).
- Integrate the v1 fan PWM-to-RPM calibration table from the accepted `analogWrite()` results.
- Test fan tach readings with separate external 10 kΩ pull-ups to 3.3 V.
- Evaluate the 6-hour stabilization rule with the real water surface behavior during production firmware validation.
- Test the immediate pump cutoff at the `without liquid` level during production firmware validation.
- Test the pump relay separately in the pump relay hardware test.
- Test the TCS34725 Clear-channel light on/off detection in the actual room.
- Use the documented 8.2 kΩ / B3950 / 10K / 25 °C parameters for production `WaterTempNtc` unless later calibration, noise, or drift evidence requires adjustment.
- Evaluate analog reference strategy only if NTC readings show unacceptable noise or drift.
- Run the SHT45 hardware test to validate basic measurement, the `0x44` I2C address, and read-error reporting before implementing the production sensor module.
- Keep SHT45 threshold and warning behavior in firmware/Home Assistant logic; do not treat SHT45 as having SHT31-style hardware alert registers.
- Leave SHT45 heater behavior as an optional later evaluation topic and do not mark it validated until real hardware results are documented.
- Confirm relay module wiring and mains safety outside firmware scope.

## Validated findings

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
- Manual fan PWM calibration `analogWrite()` run completed successfully.
- Observed analogWrite-based minimum startup for both fans at 10% effective PWM; fan 1 alone started at 8%, fan 2 did not.
- Observed analogWrite-based minimum stable running for both fans at 8% effective PWM after spin-up; fan 1 alone kept running at 5%, fan 2 did not.
- Collected 5%-step analogWrite-based RPM data from 0% through 100%; this data is documented in `hardware-tests/fan-pwm-calibration/README.md`.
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
- Validate the pump sensor-failure warning near the pump control before allowing manual override workflows.
- Validate the Home Assistant workflow for selecting, editing, and saving User Preset 1-4 RGBW values.
- Defer final Lovelace dashboard and automation YAML until entity names and types are stable.

## Known technical risks

- Custom approximately 25 kHz fan PWM would require low-level timer configuration and TCC0 ownership if revisited.
- TCS34725 on/off detection may be unreliable due to daylight and room lighting.
- Water level signal may fluctuate because of pump-induced waves.
- EEPROM is not continuously read during runtime; RAM is the source of truth after boot.
- `NTC_Thermistor` version selection may need revisiting.
- Production RTC scheduling still needs integrated validation even though the standalone RTClib Alarm1 / D2 behavior passed.
- ArduinoHA entity behavior may differ between simple proof-of-concept tests and the fully integrated device.
- Pump safety depends on correct external relay wiring, enclosure, isolation, and mains handling, which firmware cannot guarantee.

## Deferred decisions

- Whether approximately 25 kHz fan PWM should be revisited if noise or compatibility problems appear.
- Exact SAMD21 timer configuration and TCC0 ownership strategy if approximately 25 kHz fan PWM is adopted later.
- Final production fan PWM-to-RPM table integration from the accepted `analogWrite()` calibration data.
- Exact fallback behavior for AUTO fan mode when SHT45 is unavailable.
- Exact Home Assistant UI layout after entities are implemented and visible.
- Exact RTC alarm reconciliation behavior after `RtcClock` integration.
- Final credentials example structure when WiFi and MQTT code is introduced.

## Out of scope for v1

- Custom MQTT payload architecture.
- Full color validation with TCS34725.
- Automatic fan restart attempts.
- NeoPixel alert display.
- AVR or Arduino Mega compatibility.
- Persisting one-off manual light commands.
- Persisting pump sensor-failure override.
- EEPROM CRC validation.
