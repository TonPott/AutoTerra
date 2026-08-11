# HA OTA uptime

## Purpose

- Validate WiFi connectivity with `Credentials.h`.
- Validate ArduinoHA MQTT discovery with one uptime sensor.
- Validate ArduinoOTA stays responsive while MQTT and periodic publishing run.
- Establish the staged HA hardware-test base before adding sensors or actuators.

## Hardware and network under test

- Arduino Nano 33 IoT.
- WiFi network reachable by the Nano 33 IoT.
- MQTT broker used by Home Assistant.
- Home Assistant MQTT discovery enabled.

No terrarium sensor or actuator wiring is required for this first test.

## Credentials setup

Copy the root-level example into the sketch folder before compiling or uploading
to real hardware:

```powershell
Copy-Item Credentials.example.h sketches/system-tests/01_ha-ota-uptime/Credentials.h
```

Then fill in WiFi, MQTT, Home Assistant device, and OTA values. Optional publish
and reconnect intervals can also be adjusted. `Credentials.h` is ignored by git
and must not be committed. The example fallback is only for build checks.

## Compile command

```powershell
$env:SKETCH = "sketches/system-tests/01_ha-ota-uptime"
.\scripts\check-arduino.ps1
```

## Upload and OTA flow

1. Upload this sketch once over USB.
2. Confirm discovery and uptime updates.
3. Compile with the repository check command.
4. Upload the generated `.bin` with `arduinoOTA.exe`.
5. Confirm the sketch starts again without USB.
6. Keep Serial Monitor closed during OTA if the local toolchain resets the board.

### Find `arduinoOTA.exe` on Windows

The executable is installed with the Arduino SAMD platform toolchain. This
snippet searches the shared AutoTerra toolchain and Arduino IDE installation,
reads each executable's version, and selects the highest installed version:

```powershell
$OtaRoots = @(
    "$env:LOCALAPPDATA\AutoTerra\arduino-cli\data\packages\arduino\tools\arduinoOTA",
    "$env:LOCALAPPDATA\Arduino15\packages\arduino\tools\arduinoOTA"
) | Where-Object { Test-Path -LiteralPath $_ }

$ArduinoOta = $OtaRoots |
    ForEach-Object {
        Get-ChildItem -LiteralPath $_ -Recurse -Filter arduinoOTA.exe -ErrorAction SilentlyContinue
    } |
    ForEach-Object {
        $VersionText = (& $_.FullName -version 2>$null | Select-Object -First 1)
        $Version = if ($VersionText -match '^(?<Version>\d+\.\d+\.\d+)') {
            [version]$Matches.Version
        } else {
            [version]'0.0.0'
        }
        [pscustomobject]@{ Path = $_.FullName; Version = $Version }
    } |
    Sort-Object Version -Descending |
    Select-Object -First 1

if (-not $ArduinoOta) {
    throw "arduinoOTA.exe not found. Prepare the Arduino toolchain first."
}

$ArduinoOta = $ArduinoOta.Path
$ArduinoOta
```

A typical Arduino IDE path is:

```text
C:\Users\<user>\AppData\Local\Arduino15\packages\arduino\tools\arduinoOTA\<version>\bin\arduinoOTA.exe
```

### Upload command

```powershell
$DeviceIp = "192.168.1.123"
$OtaPassword = "your-ota-password"
$Binary = ".build\sketches_system-tests_01_ha-ota-uptime\01_ha-ota-uptime.ino.bin"

& $ArduinoOta `
    -address $DeviceIp `
    -port 65280 `
    -username arduino `
    -password $OtaPassword `
    -sketch $Binary `
    -upload /sketch `
    -b
```

Port `65280`, username `arduino`, `/sketch`, and `-b` match the Arduino SAMD
1.8.14 OTA upload recipe. Do not commit the OTA password.

The currently highest installed executable is Arduino15 `arduinoOTA.exe` 1.3.0.
It has a fixed timeout of about 10 seconds and exposes no timeout option.
`Error flashing the sketch` after roughly 10 seconds is therefore not, by
itself, proof that the board rejected the image. Do not immediately upload a
second time. Wait for the board to finish and reboot, then verify:

- the device is reachable again,
- `Sketch Identity` shows the requested revision,
- `Reset Cause` and uptime show the expected restart.

## Expected Home Assistant entity

- `terrarium_ha_test_uptime_seconds`
  - unit: `s`
  - device class: `duration`
  - state class: `total_increasing`

The entity updates at `AUTOTERRA_UPTIME_PUBLISH_INTERVAL_MS` and republishes
after MQTT reconnect.

## Expected Serial output

At 115200 baud, when Serial is attached:

```text
AutoTerra hardware test 1: OTA + MQTT uptime
Starting WiFi connection attempt for SSID: ...
WiFi status changed: ...
ArduinoOTA ready as ...
MQTT connected; queued uptime republish.
UPTIME,seconds=...
STATUS,uptime_s=...,wifi_status=...,mqtt_connected=...,ota_started=...
```

The sketch waits only briefly for Serial and continues without it.

## Validation checklist before Test 2

- Home Assistant discovers the device.
- Uptime updates and republishes after MQTT reconnect.
- OTA upload succeeds after the first USB upload.
- The sketch remains reachable without Serial attached.
- Findings are recorded before adding more hardware.

## Result notes

Validated successfully on real hardware on 2026-06-18: Home Assistant and MQTT
showed regular uptime updates, OTA completed, and standalone operation worked.
Test 1 is accepted.
