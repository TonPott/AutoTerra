# HA RTC alarm interrupt

## Purpose

This is staged Home Assistant integration test 3. It retains the validated
WiFi, MQTT, ArduinoOTA, uptime, water-level, and TCS34725 behavior from Test 2,
then adds:

- DS3231 connection testing after boot,
- a textual RTC test status in Home Assistant,
- Alarm1 set to 30 seconds after the current RTC time,
- a real falling-edge interrupt on D2,
- non-blocking alarm handling while OTA and MQTT remain serviced.

The TCS34725 interrupt remains part of measurement handling, but its diagnostic
counter from Test 2 is intentionally not exposed in this or later tests.

## Wiring

Water-level sensor and TCS34725 wiring remain unchanged:

- water-level frequency output -> A1,
- TCS34725 SDA/SCL -> A4/A5,
- TCS34725 LED control -> D4,
- TCS34725 open-drain INT -> A7.

DS3231 wiring:

- SDA/SCL -> A4/A5,
- open-drain INT/SQW -> D2,
- common ground,
- 3.3 V safe module supply and I2C pull-ups.

D2 is PB10 / EXTERNAL_INT_10 in the Arduino SAMD 1.8.14 Nano 33 IoT variant.
It uses INPUT_PULLUP and a falling-edge interrupt. D8 remains reserved for the
optional DS3231 32kHz output and is not used here.

## Credentials

Copy the validated local credentials from Test 2 without committing them:

    Copy-Item sketches/system-tests/02_ha-water-tcs/Credentials.h sketches/system-tests/03_ha-rtc-alarm/Credentials.h

Without a local Credentials.h, the sketch uses the root
Credentials.example.h fallback for compilation only.

## RTC alarm behavior

At boot, the sketch:

1. connects to the DS3231,
2. disables both alarms and clears stale alarm flags,
3. selects alarm output mode and verifies that D2 is released HIGH,
4. attaches a falling-edge interrupt to D2,
5. sets Alarm1 for rtc.now() plus 30 seconds,
6. continues servicing WiFi, MQTT, OTA, water, and TCS processing.

The ISR only sets a volatile flag. The main loop consumes that flag, checks the
DS3231 Alarm1 flag, changes the HA state to Alarm, then clears and disables
Alarm1 so D2 returns HIGH. No I2C operation occurs inside the ISR.

This test deliberately uses the RTC's existing time. NTP synchronization starts
in Test 4. A 90-second non-blocking timeout reports a missing interrupt without
substituting polling for the interrupt test.

Possible terrarium_rtc_test_status values:

| Status | Meaning |
|---|---|
| STARTING | RTC setup has not completed |
| RTC_NOT_FOUND | rtc.begin() failed |
| RTC_INTERRUPT_UNAVAILABLE | D2 is not mapped to an external interrupt |
| RTC_INTERRUPT_STUCK_LOW | stale flags were cleared but INT/SQW remained LOW |
| ALARM_SETUP_FAILED | RTClib could not configure Alarm1 |
| WAITING_FOR_ALARM | RTC connection and Alarm1 setup succeeded |
| Alarm | D2 generated the expected falling-edge interrupt |
| ALARM_TIMEOUT | no D2 interrupt arrived within 90 seconds |

## Home Assistant entities

The Test 2 entities remain except for terrarium_light_interrupt_count.
Because MQTT discovery is retained, Home Assistant may keep the old Test 2
counter entity after the firmware change; remove that stale entity once from HA or
MQTT Explorer. Test 3 does not publish or update it.

Test 3 adds:

| Object ID | Value |
|---|---|
| terrarium_rtc_test_status | textual RTC connection/alarm result |

The status is published immediately when MQTT is connected and republished
after every MQTT reconnect.

## Compile command

    $env:SKETCH = "sketches/system-tests/03_ha-rtc-alarm"
    .\scripts\check-arduino.ps1

## OTA upload on Windows

Compile first, then locate arduinoOTA.exe:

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
        throw "arduinoOTA.exe not found. Run scripts/setup-arduino.ps1 once."
    }

Set the Nano IP and local OTA password, then upload:

    $DeviceIp = "192.168.1.123"
    $OtaPassword = "your-ota-password"
    $Binary = ".build\sketches_system-tests_03_ha-rtc-alarm\03_ha-rtc-alarm.ino.bin"

    & $ArduinoOta `
        -address $DeviceIp `
        -port 65280 `
        -username arduino `
        -password $OtaPassword `
        -sketch $Binary `
        -upload /sketch `
        -b

Keep Serial Monitor closed during OTA upload.

## Expected Serial output

    AutoTerra hardware test 3: sensors + RTC alarm interrupt
    Liquid sensor interrupt attached on A1 falling edges.
    TCS34725 initialization: ok
    TCS34725 A7 data-ready interrupt: attached
    RTC,status=WAITING_FOR_ALARM
    RTC connection: ok, lost_power=...
    RTC Alarm1 target: YYYY-MM-DD HH:MM:SS
    RTC D2 alarm interrupt attached on falling edges.
    ArduinoOTA ready as ...
    MQTT connected; queued state republish.
    RTC,status=Alarm
    RTC Alarm1 interrupt received, alarm_flag=set, D2_after_clear=HIGH

Serial remains optional and is never required for boot or operation.

## Safety notes

- All signals connected to the Nano must be 3.3 V safe.
- Shared I2C pull-ups must not expose A4/A5 to 5 V.
- DS3231 INT/SQW must connect to D2, not the 32kHz output.
- Keep all module grounds common.
- This test does not control pump, mains hardware, or IR output.

## Validation checklist before Test 4

- Home Assistant discovers terrarium_rtc_test_status.
- Initial successful state is WAITING_FOR_ALARM.
- Approximately 30 seconds after boot, the state changes to Alarm.
- Serial reports alarm_flag=set.
- D2 returns HIGH after the alarm is cleared.
- Water-level and TCS values continue updating.
- MQTT reconnect republishes the current RTC status.
- OTA remains reachable while waiting for and after the alarm.
- The sketch boots and runs without Serial attached.
## Result notes

- Test 3 passed on hardware.
- D2 generated the expected Alarm1 interrupt after 30 seconds.
- Home Assistant displayed the Alarm state.
- Water-level, TCS34725, MQTT, and OTA behavior remained operational.
