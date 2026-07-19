# HA NTP sync and daily RTC alarms

## Purpose

This is staged Home Assistant integration test 4. It retains the validated
WiFi, MQTT, ArduinoOTA, uptime, water-level, TCS34725, DS3231, and D2 interrupt
behavior from Test 3. It replaces the 30-second test alarm with:

- non-blocking startup synchronization from a configured NTP server,
- conversion from NTP UTC to fixed UTC+02:00 test time,
- DS3231 Alarm1 at the next local 07:00,
- DS3231 Alarm2 at the next local 15:00,
- interrupt-driven alarm identification and daily rearming.

Do not proceed to IR output until NTP synchronization, both alarm targets, and
OTA reachability have been validated on the real hardware.

## Credentials

Test 4 requires these additional fields:

    constexpr const char* AUTOTERRA_NTP_SERVER = "pool.ntp.org";

Copy the Test 3 credentials, then add or adjust those fields:

    Copy-Item hardware-tests/ha-rtc-alarm/Credentials.h hardware-tests/ha-ntp-rtc-alarms/Credentials.h

NTP always supplies UTC. For this staged hardware test, the sketch applies a
fixed UTC+02:00 offset (Central European Summer Time). The offset is deliberately
not configurable and no timezone field is required in Credentials.h. This keeps
the test focused on NTP, RTC alarms, OTA responsiveness, and Home Assistant
publication. It will be one hour fast during Central European winter time.

The production timezone source and automatic summer/winter handling remain a
separate design decision.

## Wiring

Wiring remains unchanged from Test 3:

- water-level frequency output -> A1,
- TCS34725 SDA/SCL -> A4/A5,
- TCS34725 LED control -> D4,
- TCS34725 open-drain INT -> A7,
- DS3231 SDA/SCL -> A4/A5,
- DS3231 open-drain INT/SQW -> D2.

D2 remains PB10 / EXTERNAL_INT_10 with INPUT_PULLUP and a falling-edge
interrupt. Outbound UDP port 123 must be allowed to the configured NTP server.

## NTP state machine

After WiFi connects, the sketch opens a local UDP socket and sends one 48-byte
NTP request. The loop continues servicing ArduinoOTA, MQTT, water, TCS, and RTC
interrupts while waiting.

- response timeout: 5 seconds,
- retry interval: 10 seconds,
- malformed or unsynchronized responses are rejected,
- RTC is adjusted only after a valid response and the fixed UTC+02:00 conversion,
- NTP synchronization repeats every 24 hours,
- no blocking wait loop or delay is used.

Each sync applies the fixed UTC+02:00 test offset. No daylight-saving transition
is evaluated in this sketch.

## RTC alarms

After successful synchronization:

1. Alarm1 is programmed for the next local 07:00.
2. Alarm2 is programmed for the next local 15:00.
3. Both use date matching, so a time already passed today is scheduled tomorrow.
4. D2 falling edges only set a volatile flag.
5. The loop reads both DS3231 alarm flags and publishes the result.
6. Both daily targets are recalculated and rearmed after every alarm interrupt.

Possible terrarium_rtc_test_status values include:

| Status | Meaning |
|---|---|
| WAITING_FOR_NTP | RTC is ready; WiFi/NTP sync has not completed |
| NTP_REQUEST_SENT | request sent; loop is waiting for UDP response |
| NTP_REQUEST_FAILED | UDP or DNS request setup failed; retry follows |
| NTP_TIMEOUT | no valid response within five seconds; retry follows |

| ALARM_SETUP_FAILED | initial 07:00/15:00 programming failed |
| WAITING_FOR_ALARMS | RTC synchronized and both alarms programmed |
| Alarm 07:00 | Alarm1 caused the D2 interrupt |
| Alarm 15:00 | Alarm2 caused the D2 interrupt |
| ALARM_REARM_FAILED | daily alarm rearming failed |
| RTC_UNEXPECTED_INTERRUPT | D2 fell without either alarm flag |

The Home Assistant entities added or reused by this stage are:

| Object ID | Value |
|---|---|
| terrarium_rtc_test_status | NTP, RTC, and alarm status |
| terrarium_rtc_time | current synchronized local RTC time as HH:MM |

The RTC time is published with the other sensor values every 10 seconds and is
republished after MQTT reconnect. It is not published before the first valid
NTP synchronization.

## TCS color diagnostics

Raw RGBC values remain internal and continue to drive calculations and later
lamp verification. Test 4 no longer exposes those raw channels in Home
Assistant. It publishes:

| Object ID | Value |
|---|---|
| terrarium_light_red_percent | red share of R+G+B in percent |
| terrarium_light_green_percent | green share of R+G+B in percent |
| terrarium_light_blue_percent | blue share of R+G+B in percent |
| terrarium_light_chromaticity_x | approximate CIE 1931 x coordinate |
| terrarium_light_chromaticity_y | approximate CIE 1931 y coordinate |
| terrarium_light_color_temperature | approximate CCT in kelvin |
| terrarium_light_lux | calculated illuminance in lux |

The three percentages sum to approximately 100 percent for a non-dark sample.
CIE x/y use the same empirical RGB-to-XYZ correlation as the Adafruit CCT
helper. They are useful for relative observation but are not
spectrophotometer-grade measurements. Invalid or dark chromaticity samples are
published as 0.000 / 0.000.

Home Assistant or MQTT discovery may retain the four old Test 2 raw-channel
entities after OTA. Remove those stale entities once; this sketch no longer
publishes their discovery or state topics.

## Compile command

    $env:SKETCH = "hardware-tests/ha-ntp-rtc-alarms"
    .\scripts\check-arduino.ps1

## OTA upload on Windows

Locate arduinoOTA.exe:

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

Upload the compiled Test 4 binary:

    $DeviceIp = "192.168.1.123"
    $OtaPassword = "your-ota-password"
    $Binary = ".build\hardware-tests_ha-ntp-rtc-alarms\ha-ntp-rtc-alarms.ino.bin"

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

    AutoTerra hardware test 4: NTP sync + daily RTC alarms
    RTC,status=WAITING_FOR_NTP
    RTC connection: ok, lost_power=...
    RTC D2 alarm interrupt attached on falling edges.
    NTP request sent to pool.ntp.org
    RTC,status=WAITING_FOR_ALARMS
    NTP UTC received; RTC test time (fixed UTC+02:00): YYYY-MM-DD HH:MM:SS
    RTC Alarm1 07:00 target: YYYY-MM-DD 07:00:00
    RTC Alarm2 15:00 target: YYYY-MM-DD 15:00:00

At an alarm:

    RTC,status=Alarm 07:00
    RTC alarm interrupt: alarm1=set, alarm2=not_set, D2_after_clear=HIGH

or:

    RTC,status=Alarm 15:00
    RTC alarm interrupt: alarm1=not_set, alarm2=set, D2_after_clear=HIGH

Serial remains optional.

## Safety notes

- All Nano signals and I2C pull-ups must be 3.3 V safe.
- DS3231 INT/SQW connects to D2, not the 32kHz output.
- Keep all grounds common.
- This test does not transmit IR or control pump or mains hardware.

## Validation checklist before Test 5

- RTC status reaches WAITING_FOR_ALARMS after boot.
- Printed RTC test time matches UTC+02:00.
- Home Assistant publishes terrarium_rtc_time as local HH:MM.
- No timezone or UTC offset credential is required.
- Alarm1 target is the next local 07:00.
- Alarm2 target is the next local 15:00.
- D2 returns HIGH after each alarm and both alarms are rearmed.
- Home Assistant reports the correct Alarm 07:00 or Alarm 15:00 result.
- Water and TCS values continue updating.
- Normalized R/G/B shares are plausible and total approximately 100 percent.
- CIE x/y respond consistently to changes in lamp color.
- MQTT reconnect republishes the current RTC status.
- OTA remains reachable during NTP retries and while waiting for alarms.
- Serial is not required for boot or continued operation.

## Hardware validation result

Test 4 passed on the Nano 33 IoT:

- RTC status reached WAITING_FOR_ALARMS and both daily alarms were reported
  correctly in Home Assistant.
- RTC time was displayed correctly and alarm scheduling remained correct across
  day boundaries.
- Water and TCS measurements continued without interruption.
- Normalized R/G/B shares totalled approximately 99.2 percent; CIE x/y reacted
  to observed light-color changes.
- All values continued publishing regularly in Home Assistant.
- Autonomous restarts and WiFi/MQTT reconnects recovered state publication.
- OTA remained reachable throughout the long-running test.

Test 4 is accepted as the base for Test 5.
