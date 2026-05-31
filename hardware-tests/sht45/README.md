# SHT45 / SHT4x sensor test

## Purpose

Manual hardware test for the Sensirion SHT45 / SHT4x air temperature and
relative humidity sensor.

This test validates basic measurement, the expected I2C address, and read-error
reporting before the production `Sht45Sensor` firmware module is implemented.
Thresholds and warnings remain future firmware and Home Assistant logic.

## Hardware under test

- Arduino Nano 33 IoT
- Sensirion SHT45 / SHT4x family sensor

## Related documentation

- [`../../HARDWARE.md`](../../HARDWARE.md)
- [`../../SPEC.md`](../../SPEC.md)
- [`../../ROADMAP.md`](../../ROADMAP.md)
- [`../../libraries.txt`](../../libraries.txt)

## Sketch name

- [`sht45.ino`](sht45.ino)

## Compile command

Run the compile check for this hardware test before uploading:

```powershell
$env:SKETCH = "hardware-tests/sht45"
.\scripts\check-arduino.ps1
```

On Linux/macOS:

```bash
SKETCH=hardware-tests/sht45 ./scripts/check-arduino.sh
```

## Upload / Serial Monitor

1. Compile and upload `hardware-tests/sht45/sht45.ino` to the Arduino Nano 33 IoT.
2. Open Serial Monitor at `115200` baud.
3. Confirm the startup banner, initialization status, and repeated measurement
   output.
4. Leave the test running long enough to observe whether reads remain stable.

## Wiring summary

- A4 = SDA
- A5 = SCL
- Use a 3.3 V safe I2C bus.
- No alert or interrupt pin is used.

## Expected I2C address

- `0x44`

The previous I2C bus scan confirmed the SHT45 / SHT4x sensor at `0x44` on the
tested hardware. This test checks only that expected address; it does not scan
the whole bus.

## Library

- Sensirion arduino-i2c-sht4x
- Include: `SensirionI2cSht4x.h`

The sketch initializes the library with `SHT45_I2C_ADDR_44` so the expected
address is explicit.

## Expected Serial output

The Serial output should include:

- test name, board, sensor, I2C address, and library note
- initialization status
- availability state: `yes` or `no`
- temperature in `°C` with one decimal place
- relative humidity in percent with one decimal place
- measurement count
- consecutive read-error count
- raw library error code and readable error text when available

## Behavior under test

- Initializes the SHT45 through the Sensirion library.
- Uses the confirmed `0x44` I2C address.
- Reads temperature and relative humidity about every 2 seconds.
- Uses `millis()` scheduling and avoids long blocking loop delays.
- Keeps running after read errors and retries on the next interval.
- Reports availability recovery after a failed read sequence.

## SHT45-specific notes

- SHT45 does not provide the SHT31-style hardware alert mode used in an earlier
  design idea.
- SHT31-style alert/register limits are not used in this project.
- Temperature and humidity thresholds remain future firmware and Home Assistant
  logic.
- The SHT45 heater is not used by this basic test. The installed library exposes
  heater measurement commands, but heater behavior remains a later optional
  evaluation topic.

## Safety notes

- Confirm 3.3 V safe supply and I2C pull-ups before connecting the sensor.

## Result Notes

- Initialization result: TODO
- Observed temperature range: TODO
- Observed humidity range: TODO
- Read stability: TODO
- Errors observed: TODO
- Final validated address: TODO
