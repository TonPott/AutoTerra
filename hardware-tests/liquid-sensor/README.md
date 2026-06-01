# Liquid sensor

## Purpose

Manual hardware test for the CQRobot multi-point photoelectric liquid level sensor.

The sketch file is:

- [`liquid-sensor.ino`](liquid-sensor.ino)

This test verifies:

- A1 frequency input wiring.
- A1 `INPUT_PULLUP` behavior.
- Interrupt pulse counting on the selected edge.
- Raw frequency calculation.
- Nominal level classification with tolerance.
- Diagnostic water-height calculation from sensor geometry.
- Short test-only classification stability.

## Hardware under test

- CQRobot multi-point photoelectric liquid level sensor
- Arduino Nano 33 IoT

## Related documentation

- [`../../HARDWARE.md`](../../HARDWARE.md)
- [`../../SPEC.md`](../../SPEC.md)
- [`../../MODULES.md`](../../MODULES.md)
- [`../../ROADMAP.md`](../../ROADMAP.md)
- [`../../libraries.txt`](../../libraries.txt)

## Wiring summary

- Sensor signal output -> A1
- A1 is configured as `INPUT_PULLUP`
- Sensor GND -> Arduino GND
- Sensor output connected to A1 must be 3.3 V safe
- The sensor is a frequency-output sensor, not an I2C device
- Do not connect this sensor to the I2C bus

Verify the sensor output voltage before connecting it to A1.

## How to run

Baud rate:

- `115200`

Compile check:

- Windows PowerShell:
  - `$env:SKETCH = "hardware-tests/liquid-sensor"`
  - `.\scripts\check-arduino.ps1`
- Linux/macOS:
  - `SKETCH=hardware-tests/liquid-sensor ./scripts/check-arduino.sh`

Upload the sketch to the Arduino Nano 33 IoT, then open Serial Monitor at `115200` baud.

## Expected nominal frequencies

| State | Nominal frequency |
|---|---:|
| Without liquid | 20 Hz |
| Level 1 | 50 Hz |
| Level 2 | 100 Hz |
| Level 3 | 200 Hz |
| Level 4 | 400 Hz |

The default classification tolerance is `10%`. A measured frequency outside the
tolerance around the nearest nominal frequency is classified as `UNKNOWN` and
prints a warning.

## Measurement method

- The sketch uses `Arduino.h` only.
- A1 is attached with `attachInterrupt(digitalPinToInterrupt(PIN_LIQUID_SENSOR), ...)`.
- Falling edges are counted.
- Pulse count is stored in a `volatile` counter.
- The main loop reads the counter atomically with `noInterrupts()` / `interrupts()`.
- The measurement window is `2000 ms`.
- Frequency is calculated as `pulses / window_seconds`.
- The loop uses `millis()` timing and repeats continuously.
- A 4-sample rolling average is printed as `filtered_frequency_hz`.
- Classification is based on the raw frequency so level changes remain visible.
- `stable_count` is a short test-only count of consecutive windows with the same classified level.

The production 6-hour stability rule is not run in real time by this test. That
rule remains production firmware behavior for noncritical level changes.

## Geometry

Sensor geometry:

| Point | Depth from sensor top |
|---|---:|
| Total sensor height | 78.2 mm |
| Level 4 | 24.4 mm |
| Level 3 | 40.4 mm |
| Level 2 | 56.4 mm |
| Level 1 | 72.4 mm |

The diagnostic water-height calculation uses:

```text
water_height_mm = SENSOR_TOP_TO_TANK_BOTTOM_MM - detected_level_depth_from_top_mm
```

The current test setup uses this calibration:

```cpp
const float SENSOR_TOP_TO_TANK_BOTTOM_MM = 155.0f;
```

This is the measured test setup value used for the manual run below. Production
firmware will receive this calibration from Home Assistant and store it in
EEPROM.

For `NO_LIQUID`, this test prints water height as `0.0 mm`. For `UNKNOWN`, water
height is unavailable and the CSV field is left empty.

## Production relationship

- Raw frequency and internal level are diagnostics.
- Normal production Home Assistant publication is water level in mm.
- Production receives mechanical calibration from Home Assistant and stores it in EEPROM.
- Production pump cutoff is based on level, not mm.
- Production pump cutoff is immediate for `NO_LIQUID` / 20 Hz.
- Production debounces noncritical level changes over 6 hours.
- This test does not control the pump relay.
- Pump relay behavior must be tested separately in the pump relay hardware test.

## Expected Serial output

Startup output includes:

- test name
- target board
- sensor pin
- expected nominal frequencies
- measurement window
- tolerance
- geometry constants
- safety notes

Each measurement prints a readable status line and one CSV-style line:

```text
LIQUID_RESULT,elapsed_ms,pulses,frequency_hz,filtered_frequency_hz,level,nominal_hz,deviation_percent,within_tolerance,water_height_mm,stable_count
```

Expected measurement fields:

- raw pulse count
- raw frequency
- filtered frequency
- classified level
- nearest nominal frequency
- deviation from nominal in percent
- whether the reading is within tolerance
- diagnostic water height in mm when available
- consecutive-window stable count

## Safety notes

- Verify the sensor output is 3.3 V safe before connecting it to A1.
- Use a common ground between the sensor and Arduino.
- Confirm wiring before applying power near water.
- This test does not control the pump relay.
- Production pump cutoff is local and based on `NO_LIQUID` / 20 Hz.

## Result notes

Manual test result, 2026-06-01:

- A1 was used because D5 does not provide the required external interrupt behavior on the Nano 33 IoT.
- Observed frequency without liquid: mostly 20.0 Hz, occasional 20.5 Hz.
- Observed frequency at Level 1: 50.0-50.5 Hz.
- Observed frequency at Level 2: 100.5-101.0 Hz after transition, with one transition sample at 97.0 Hz still within tolerance.
- Observed frequency at Level 3: 201.5-202.0 Hz after transition, with one transition sample at 197.0 Hz still within tolerance.
- Observed frequency at Level 4: 403.0-403.5 Hz.
- Classification stability: stable at each held level after transition samples.
- Warnings/errors observed: expected `UNKNOWN` classifications during level transitions at 22.5 Hz and 233.0 Hz.
- Whether 10% tolerance appears appropriate: yes for this manual run.
- Real sensor-top-to-tank-bottom calibration distance: 155.0 mm.
