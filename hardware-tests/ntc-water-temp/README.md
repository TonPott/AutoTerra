# NTC water temperature

## Purpose

- Validate the A0 analog input wiring for the B3950 10K NTC water temperature sensor.
- Check ADC reading behavior and near-rail fault diagnostics.
- Verify the documented voltage divider assumptions.
- Verify NTC_Thermistor conversion output in Celsius, Fahrenheit, and Kelvin.

## Hardware under test

- B3950 10K NTC
- 8.2 kOhm reference resistor
- Arduino Nano 33 IoT
- A0 analog input

## Related documentation

- [`../../HARDWARE.md`](../../HARDWARE.md)
- [`../../SPEC.md`](../../SPEC.md)
- [`../../ROADMAP.md`](../../ROADMAP.md)
- [`../../libraries.txt`](../../libraries.txt)

## Sketch name

- `hardware-tests/ntc-water-temp/ntc-water-temp.ino`

## Compile command

Windows PowerShell:

```powershell
$env:SKETCH = "hardware-tests/ntc-water-temp"
.\scripts\check-arduino.ps1
```

Linux/macOS:

```bash
SKETCH=hardware-tests/ntc-water-temp ./scripts/check-arduino.sh
```

## Upload and Serial Monitor

1. Compile the sketch with the command above.
2. Upload `hardware-tests/ntc-water-temp/ntc-water-temp.ino` to the Arduino Nano 33 IoT.
3. Open Serial Monitor at `115200` baud.
4. Observe one measurement about every 2 seconds.
5. Touch or gently warm the NTC and confirm that reported temperature rises.

## Wiring summary

- A0 is the analog input.
- `3.3 V -> 8.2 kOhm fixed resistor -> A0 -> B3950 10K NTC -> GND`
- The 8.2 kOhm resistor is the upper reference leg.
- The NTC is the lower leg to GND.
- AREF is not connected in v1.
- Do not use an external AREF.

## Constants

- Reference resistor: 8.2 kOhm
- Nominal NTC resistance: 10 kOhm
- B value: 3950
- Nominal temperature: 25 deg C

## Library

- `NTC_Thermistor`
- The repository currently pins `NTC_Thermistor` version `1.1.4`.
- Version 1.1.4 uses a fixed 10-bit ADC maximum internally, so this test explicitly configures 10-bit ADC resolution and prints the configured max ADC count.

## Expected Serial output

The startup banner prints the test name, board, sensor, pin, resistor values, ADC configuration, and wiring assumptions.

Each measurement prints:

- measurement counter
- averaged raw ADC value
- voltage ratio
- diagnostic NTC resistance estimate
- Celsius
- Fahrenheit
- Kelvin
- warnings for near-rail ADC readings

## Wiring behavior

- Warming the NTC should increase reported temperature.
- With this divider, warming the NTC should reduce NTC resistance.
- Lower NTC resistance should lower the A0 voltage.
- Higher water temperature should generally reduce the raw ADC value.

## Expected result

- Plausible water temperature.
- Stable ADC readings.
- Raw ADC values remain away from 0 and max count during normal operation.
- Celsius rises when the NTC is warmed.
- Raw ADC generally falls when the NTC is warmed.
- No need for external AREF unless later evidence shows unacceptable noise or drift.

## Safety notes

- Keep the analog divider referenced to 3.3 V and GND.
- Protect the board from water during probe handling.
- Do not connect an external AREF.

## Result notes

- Room/water reference condition: TODO
- Observed raw ADC: TODO
- Observed Celsius/Fahrenheit/Kelvin: TODO
- Response when warming the NTC: TODO
- Errors/warnings observed: TODO
- Whether the 8.2 kOhm reference resistor works acceptably: TODO
