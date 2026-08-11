# HA water level and TCS34725

## Purpose

This is staged Home Assistant integration test 2. It retains the validated
WiFi, MQTT, uptime, and ArduinoOTA behavior from `01_ha-ota-uptime`, then adds:

- CQRobot water-level frequency measurement and level classification,
- diagnostic water height in millimeters,
- TCS34725 raw RGB and Clear values,
- TCS34725 color temperature and illuminance,
- Home Assistant entities for all test values.

Do not proceed to the RTC alarm test until this sketch has been validated over
time on the real hardware and OTA remains reliable.

## Wiring

Water-level sensor:

- frequency output -> A1,
- A1 uses `INPUT_PULLUP` and a falling-edge interrupt,
- sensor output must be 3.3 V safe,
- common ground is required.

TCS34725:

- SDA -> A4,
- SCL -> A5,
- LED control -> D4, commanded LOW so the sensor LED remains off,
- open-drain INT -> A7 with `INPUT_PULLUP` and a falling-edge interrupt.

The initially observed always-on LED state could not be reproduced. With the
module control pin connected to D4, the LED now remains off while D4 is LOW.

## Credentials

Copy the already validated local credentials from Test 1 without committing
them:

```powershell
Copy-Item sketches/system-tests/01_ha-ota-uptime/Credentials.h sketches/system-tests/02_ha-water-tcs/Credentials.h
```

If no local `Credentials.h` exists, the sketch compiles with the root
`Credentials.example.h` fallback, but those placeholder values are not suitable
for upload to the real device.

## Measurement behavior

Water level:

- counts A1 falling edges continuously,
- measures frequency in non-blocking 2-second windows,
- keeps the existing four-sample rolling average for Serial diagnostics,
- classifies the raw frequency against 20/50/100/200/400 Hz with 10% tolerance,
- publishes the classified level, raw frequency, validity, and water height,
- uses 76 mm from the sensor top edge to the tank bottom.

Expected diagnostic heights with the 76 mm calibration are 3.6 mm at Level 1,
19.6 mm at Level 2, 35.6 mm at Level 3, and 51.6 mm at Level 4. `NO_LIQUID`
remains 0 mm.

TCS34725:

- uses 154 ms integration time and 1x gain,
- configures A7 as an active-LOW data-ready interrupt with no persistence,
- keeps the ISR limited to a flag and interrupt counter,
- reads channel registers and clears the latched TCS interrupt in `loop()`,
- evaluates every completed integration with the Adafruit `getRawData_noDelay()` direct-register approach,
- clears the TCS interrupt after every read and publishes the latest completed reading every 10 seconds,
- calculates color temperature with Adafruit's DN40 calculation and lux with
  the library helper.

Sensor values publish every 10 seconds. Current values and availability are
republished after MQTT reconnect. `ArduinoOTA.poll()` and `mqtt.loop()` continue
to run between all measurements.

## Home Assistant entities

| Object ID | Value |
|---|---|
| `terrarium_ha_test_uptime_seconds` | uptime in seconds |
| `terrarium_water_level` | `NO_LIQUID`, `LEVEL_1` ... `LEVEL_4`, or `UNKNOWN` |
| `terrarium_water_level_mm` | diagnostic water height in mm |
| `terrarium_water_level_frequency` | raw frequency in Hz |
| `terrarium_water_level_valid` | classification within 10% tolerance |
| `terrarium_light_red_raw` | raw red channel |
| `terrarium_light_green_raw` | raw green channel |
| `terrarium_light_blue_raw` | raw blue channel |
| `terrarium_light_clear_raw` | raw Clear channel |
| `terrarium_light_interrupt_count` | A7 data-ready interrupts; approximately 23,400/hour or 164,000 after seven hours at 154 ms |
| `terrarium_light_color_temperature` | calculated color temperature in K |
| `terrarium_light_lux` | calculated illuminance in lx |
| `terrarium_light_sensor_available` | TCS34725 initialization and A7 interrupt availability |

## Compile command

```powershell
$env:SKETCH = "sketches/system-tests/02_ha-water-tcs"
.\scripts\check-arduino.ps1
```

## OTA upload on Windows

Compile first with the command above. Then locate `arduinoOTA.exe` in either
the shared AutoTerra toolchain or a regular Arduino IDE installation:

```powershell
$OtaRoots = @(
    "$env:LOCALAPPDATA\AutoTerra\arduino-cli\data\packages\arduino\tools\arduinoOTA",
    "$env:LOCALAPPDATA\Arduino15\packages\arduino\tools\arduinoOTA"
) | Where-Object { Test-Path -LiteralPath $_ }

$ArduinoOta = $OtaRoots |
    ForEach-Object {
        Get-ChildItem -LiteralPath $_ -Recurse -Filter arduinoOTA.exe -ErrorAction SilentlyContinue
    } |
    Sort-Object LastWriteTime -Descending |
    Select-Object -First 1 -ExpandProperty FullName

if (-not $ArduinoOta) {
    throw "arduinoOTA.exe not found. Prepare the Arduino toolchain first."
}
```

Set the Nano's IP and the password from
`sketches/system-tests/02_ha-water-tcs/Credentials.h`, then upload the compiled binary:

```powershell
$DeviceIp = "192.168.1.123"
$OtaPassword = "your-ota-password"
$Binary = ".build\sketches_system-tests_02_ha-water-tcs\02_ha-water-tcs.ino.bin"

& $ArduinoOta `
    -address $DeviceIp `
    -port 65280 `
    -username arduino `
    -password $OtaPassword `
    -sketch $Binary `
    -upload /sketch `
    -b
```

The IP is printed during WiFi startup and is also available from the router or
Home Assistant. Keep Serial Monitor closed during upload. Port `65280`, username
`arduino`, `/sketch`, and `-b` match the Arduino SAMD 1.8.14 platform recipe.
The OTA password remains local and must not be committed.

## Expected Serial output

```text
AutoTerra hardware test 2: OTA + MQTT + water level + TCS34725
Liquid sensor interrupt attached on A1 falling edges.
TCS34725 initialization: ok
TCS34725 D4 commanded LOW; digital readback=LOW
TCS34725 A7 data-ready interrupt: attached
ArduinoOTA ready as ...
MQTT connected; queued state republish.
LIQUID,raw_hz=...,filtered_hz=...,level=...,water_height_mm=...
TCS34725,color_temp_k=...,lux=...,r=...,g=...,b=...,c=...
```

Serial remains optional and is never required for normal operation.

## Safety notes

- Verify the water-level sensor output is 3.3 V safe before connecting A1.
- Keep all sensor and Arduino grounds common.
- Ensure I2C pull-ups are 3.3 V safe.
- This test does not control the pump or any mains-connected hardware.
- Avoid looking directly into bright LEDs during close-up work.

## Validation checklist before Test 3

- Home Assistant discovers every listed entity.
- Water-level frequency and classification match the standalone test.
- Water-height values match the 76 mm test calibration.
- RGB, Clear, color temperature, and lux values update over time.
- TCS readings respond plausibly to changes in illumination and color.
- `terrarium_light_interrupt_count` increases for every completed TCS integration.
- MQTT reconnect republishes current sensor states.
- OTA upload remains successful while both sensors are active.
- Serial is not required for boot or continued operation.

## Result notes

- The initially observed always-on LED state was not reproducible.
- With the module LED/control pin connected to D4 and D4 commanded LOW, the LED
  remains off as intended.
- A7 data-ready interrupt handling and the resulting light values were validated
  successfully on hardware.
- Test 2 is accepted. Its HA interrupt counter remains diagnostic for this stage
  only and is not carried into later combined tests.
