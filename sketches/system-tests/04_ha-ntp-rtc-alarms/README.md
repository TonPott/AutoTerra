# HA NTP sync and daily RTC alarms 4r1

## Purpose

System Test 4r1 keeps the historical Test 4 interface: WiFi, MQTT,
ArduinoOTA, uptime, water level, TCS34725 color values, NTP with fixed
UTC+02:00, and date-based DS3231 alarms at 07:00 and 15:00.

Revision 4r1 rebuilds the RTC, TCS, I2C, MQTT, and watchdog foundation from
hardware-confirmed patterns. System Test 17 was not used as a reference.
The historical Test 4 passed on hardware; 4r1 must be validated again.

Sketch identity: 04_ha-ntp-rtc-alarms.ino - 4r1

## Credentials

Copy Test 3 Credentials.h to this directory and provide:

    constexpr const char* AUTOTERRA_NTP_SERVER = "pool.ntp.org";

Credentials.h remains local and ignored by Git. NTP supplies UTC; this test
always adds two hours. Automatic daylight-saving handling is outside this
test, so it is one hour fast during Central European winter time.

## Wiring and safe outputs

- water-level frequency output -> A1
- TCS34725 SDA/SCL -> A4/A5
- TCS34725 LED control -> D4
- TCS34725 open-drain INT -> A7
- DS3231 SDA/SCL -> A4/A5
- DS3231 open-drain INT/SQW -> D2
- optional DS3231 32 kHz -> D8, input only

D2, A1, and A7 are interrupt-capable in the compiled Nano 33 IoT SAMD variant
and use separate EIC channels. A7 and D2 use INPUT_PULLUP.

Before Serial starts, D3 and D4 are LOW, D6 is HIGH, and D11 is LOW. D6 HIGH
means effective fan PWM is zero because the driver is inverting. This test
does not send IR or operate a pump. All I2C pull-ups and Nano signals must be
3.3 V safe. UDP port 123 must be available for NTP.

## Startup and offline operation

WiFi, OTA, and MQTT are serviced first. I2C is not touched during a fixed
20-second OTA rescue period. Afterward I2C starts even without WiFi, MQTT, or
NTP. Before every Wire start, the sketch releases the bus with up to nine SCL
pulses and a STOP condition.

With valid stored RTC time, the next 07:00 and 15:00 alarms are programmed
immediately and continue without networking. Boot never replays missed alarms.
If the DS3231 oscillator-stop flag indicates invalid time, alarms remain
disabled until an NTP write has been read back successfully.

## RTC and NTP

- Both alarms use date matching and are recalculated after every real alarm.
- D2 is accepted only when the checked status register has A1F or A2F set.
- A D2 edge without flags is logged to Serial and does not alter HA status.
- Alarm flags are cleared and verified before rearming.
- NTP retries after a five-second timeout, then every ten seconds.
- NTP writeback is checked before alarms are enabled.
- NTP refreshes every 24 hours when networking is available.
- RTC Available means checked address/register transport succeeded.
- Invalid time and unavailable hardware are separate states.

## TCS interrupt measurement

The TCS34725 uses 154 ms, gain 1x, PERS_NONE, and A7 FALLING. The ISR only
sets a flag. STATUS plus RGBC are read atomically as nine auto-incremented
bytes from register 0x13. A sample requires both AINT and AVALID, followed by
a checked interrupt clear. Three consecutive failed/stale cycles are needed
before availability falls; recovery runs every ten seconds.

Clear values of at least 62258 produce status SATURATED, but historical R/G/B
percentages, CIE x/y, CCT, and lux continue to publish. The established
Adafruit lux calculation is retained; the isolated test's experimental CPL
formula is not used.

## Recovery and watchdog

TCS and RTC recover independently every ten seconds. If both remain
unavailable for 15 seconds, the whole bus is released and restarted. Device
I2C counters are monotonic during one boot and count failed address,
transport, register, or device operations. Semantic stale samples alone do
not increase an I2C counter.

With WiFi connected, 60 seconds without MQTT triggers a hard MQTT-client
reinitialization. WiFi, OTA, RTC alarms, NTP, TCS, and water state are not
restarted. MQTT reconnect republishes state only.

The SAMD watchdog is approximately 32 seconds. A retained phase marker is
written before potentially blocking work. OTA disables the watchdog during
transfer and before applying the image; OTA errors restore it.

## Home Assistant entities

Exactly 23 ArduinoHA entities are configured. The original 15 object IDs stay
unchanged:

| Object ID | Value |
|---|---|
| terrarium_ha_test_uptime_seconds | rollover-safe uptime in seconds |
| terrarium_water_level | classified water level |
| terrarium_water_level_mm | water height |
| terrarium_water_level_frequency | measured frequency |
| terrarium_water_level_valid | valid classification |
| terrarium_light_red_percent | red share |
| terrarium_light_green_percent | green share |
| terrarium_light_blue_percent | blue share |
| terrarium_light_chromaticity_x | approximate CIE x |
| terrarium_light_chromaticity_y | approximate CIE y |
| terrarium_rtc_test_status | RTC, NTP, and alarm status |
| terrarium_rtc_time | local HH:MM |
| terrarium_light_color_temperature | approximate CCT |
| terrarium_light_lux | established project lux |
| terrarium_light_sensor_available | TCS interrupt path available |

Revision 4r1 adds:

| Object ID | Value |
|---|---|
| terrarium_test4_sketch_identity | sketch name and revision |
| terrarium_tcs_status | TCS state and recovery result |
| terrarium_tcs_i2c_error_count | TCS I2C failures this boot |
| terrarium_rtc_available | checked RTC availability |
| terrarium_rtc_i2c_error_count | RTC I2C failures this boot |
| terrarium_mqtt_recovery_count | hard MQTT reinitializations |
| terrarium_test4_reset_cause | SAMD reset cause |
| terrarium_test4_last_watchdog_phase | retained watchdog phase |

Sketch Identity is sent once per MQTT connection. Water numeric values, TCS
derived values, and RTC time use 30-second expire_after. UNKNOWN water level
does not refresh stale frequency or height. Failed TCS/RTC reads do not
refresh old numeric values.

## Status values

TCS34725 Status can report:

| Status | Meaning |
|---|---|
| STARTING / I2C_INITIALIZING | startup |
| OK | valid sample |
| SATURATED | valid sample with Clear >= 62258 |
| RECOVERY | individual recovery |
| I2C_BUS_RECOVERY / I2C_BUS_STUCK | shared recovery / stuck bus |
| ADDRESS_MISSING / TRANSPORT_ERROR | address NACK or checked transport failure |
| DEVICE_ID_INVALID / BEGIN_FAILED | wrong device or init failed |
| REGISTER_OR_CLEAR_FAILED | configuration failed |
| LATCHED_INTERRUPT_RECOVERED | missed edge recovered from STATUS |
| DATA_STALE | no completed integration |
| AINT_MISSING / AVALID_MISSING / AINT_AVALID_MISSING | rejected sample |
| SAMPLE_READ_FAILED / STALE_REGISTER_READ_FAILED | checked read failed |
| INTERRUPT_CLEAR_FAILED | checked clear failed |
| FAILURE_CONFIRMED | three consecutive failures |

RTC Test Status can report:

| Status | Meaning |
|---|---|
| I2C_INITIALIZING / RTC_RECOVERY / I2C_BUS_RECOVERY | recovery state |
| RTC_ADDRESS_MISSING | RTC address NACK |
| RTC_REGISTER_OR_TRANSPORT_FAILED | checked register/transport failure |
| RTC_INTERRUPT_UNAVAILABLE | D2 unavailable |
| RTC_TIME_INVALID_WAITING_FOR_NTP | RTC present, time invalid |
| WAITING_FOR_ALARMS_NTP_PENDING | local alarms active before NTP |
| WAITING_FOR_ALARMS_OFFLINE | local alarms active without WiFi |
| NTP_REQUEST_SENT / NTP_REQUEST_FAILED / NTP_TIMEOUT | NTP progress |
| NTP_TIMEOUT_ALARMS_ACTIVE | NTP failed, local alarms remain active |
| NTP_RTC_VERIFY_FAILED | write/readback failed |
| WAITING_FOR_ALARMS | synchronized and armed |
| Alarm 07:00 / Alarm 15:00 / Alarm 07:00 + 15:00 | alarm flags |
| ALARM_SETUP_FAILED / ALARM_REARM_FAILED | programming failed |
| RTC_ALARM_REGISTER_FAILED / RTC_ALARM_CLEAR_FAILED | alarm I2C failure |
| RTC_TIME_READ_FAILED | checked time read failed |
| I2C_BUS_STUCK | bus could not be released |

## Compile

    $env:SKETCH = "sketches/system-tests/04_ha-ntp-rtc-alarms"
    .\scripts\check-arduino.ps1

## OTA upload on Windows

Find the newest arduinoOTA.exe below either:

    $env:LOCALAPPDATA\AutoTerra\arduino-cli\data\packages\arduino\tools\arduinoOTA
    $env:LOCALAPPDATA\Arduino15\packages\arduino\tools\arduinoOTA

The compiled binary is:

    .build\sketches_system-tests_04_ha-ntp-rtc-alarms\04_ha-ntp-rtc-alarms.ino.bin

Example upload:

    & $ArduinoOta -address $DeviceIp -port 65280 -username arduino -password $OtaPassword -sketch $Binary -upload /sketch -b

arduinoOTA 1.3.0 may report Error flashing the sketch after its fixed roughly
ten-second timeout while the board is still applying a valid image. Wait,
then verify Sketch Identity, Reset Cause, and reachability before declaring
the upload failed. Serial remains optional.

## 4r1 hardware checklist

- Boot with valid RTC time and no WiFi/MQTT; both alarms are armed.
- Verify 07:00, 15:00, daily rearming, and a day boundary.
- Trigger invalid RTC time and later NTP recovery.
- Disconnect/reconnect TCS and RTC separately.
- Trigger shared-bus failure and inspect reset cause/watchdog phase.
- Reach TCS saturation; values continue with SATURATED.
- Verify stale water/TCS/RTC values expire.
- Stop MQTT for more than 60 seconds and verify recovery/republish.
- MQTT reconnect must not create an unexpected RTC interrupt status.
- OTA works during NTP wait, sensor recovery, and alarm operation.
- HA shows exactly 23 entities and monotonic counters.
- D3, D4, D11 remain LOW and effective fan PWM remains zero.

## Hardware validation history

The historical Test 4 passed on Nano 33 IoT: NTP/RTC time, both alarms,
day-boundary scheduling, water/TCS publication, restart/reconnect, and OTA
worked. R/G/B shares totalled about 99.2 percent and CIE x/y reacted to color.

That result applies only to the historical implementation. Revision 4r1 is
currently **awaiting hardware revalidation** and is not yet an accepted base
for later system tests.
