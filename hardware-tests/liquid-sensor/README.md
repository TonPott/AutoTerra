# Liquid sensor

## Purpose

Manual hardware test for the CQRobot multi-point photoelectric liquid level sensor.

The sketch file is:

- [`liquid-sensor.ino`](liquid-sensor.ino)

This test verifies:

- D5 frequency input wiring.
- D5 `INPUT_PULLUP` behavior.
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

- Sensor signal output -> D5
- D5 is configured as `INPUT_PULLUP`
- Sensor GND -> Arduino GND
- Sensor output connected to D5 must be 3.3 V safe
- The sensor is a frequency-output sensor, not an I2C device
- Do not connect this sensor to the I2C bus

Verify the sensor output voltage before connecting it to D5.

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
- D5 is attached with `attachInterrupt(digitalPinToInterrupt(5), ...)`.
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

The sketch defines this placeholder calibration:

```cpp
const float SENSOR_TOP_TO_TANK_BOTTOM_MM = 100.0f;
```

This is a test value only. Change it to match the real tank setup before using
the mm diagnostic. Production firmware will receive this calibration from Home
Assistant and store it in EEPROM.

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

- Verify the sensor output is 3.3 V safe before connecting it to D5.
- Use a common ground between the sensor and Arduino.
- Confirm wiring before applying power near water.
- This test does not control the pump relay.
- Production pump cutoff is local and based on `NO_LIQUID` / 20 Hz.

## Result notes

TODO: Add measured results after hardware test.

- Observed frequency without liquid:
- Observed frequency at Level 1:
- Observed frequency at Level 2:
- Observed frequency at Level 3:
- Observed frequency at Level 4:
- Classification stability:
- Warnings/errors observed:
- Whether 10% tolerance appears appropriate:
- Real sensor-top-to-tank-bottom calibration distance, if known:
