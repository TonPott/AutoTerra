# HA SHT45 integration

## Purpose

This is staged Home Assistant integration Test 7. It retains all validated
behavior from Test 6 and adds SHT45 air temperature and relative humidity. It
also exercises recovery when an I2C module becomes unavailable without letting
an I2C fault permanently remove WiFi, MQTT, or OTA access.

The SHT45 is measured every 30 seconds. Current sensor values and RTC time are
published every 60 seconds. Availability and error-status changes are published
immediately.

## Credentials

Copy the validated local Test 6 credentials into this sketch folder:

    Copy-Item sketches/system-tests/06_ha-lamp-tcs-verification/Credentials.h sketches/system-tests/07_ha-sht45-integration/Credentials.h

`Credentials.h` remains ignored by Git. No new fields are required.

## Wiring

Wiring from Test 6 remains unchanged. Add the SHT45 to the shared I2C bus:

- SHT45 VCC -> Nano 3V3
- SHT45 GND -> common GND
- SHT45 SDA -> A4 / SDA
- SHT45 SCL -> A5 / SCL

The sketch uses the validated fixed SHT45 address `0x44`. The TCS34725,
DS3231, and AT24C32 remain on the same I2C bus.

Do not hot-plug I2C modules during normal operation. The disconnect tests below
are deliberate fault injection with low-voltage test hardware only. They can
interrupt an active transaction or hold SDA/SCL LOW.

## Runtime behavior

WiFi, MQTT, and ArduinoOTA start before I2C. The sketch leaves a 20-second OTA
rescue window after every boot, then releases a stuck bus with up to nine SCL
pulses and a STOP condition before starting `Wire`. If SDA or SCL remains LOW,
the sketch reports `I2C_BUS_STUCK` and retries without entering a Wire
transaction.

A SAMD watchdog is fed by the non-blocking main loop. It resets the controller
after approximately 16 seconds if a Wire transaction or another routine stalls.
The recurring 20-second startup window then allows an OTA repair even while a
module keeps causing the fault. The watchdog is suspended during an OTA transfer. It is restored after an OTA
error; on success it remains stopped while InternalStorage copies flash with
interrupts disabled, then the new sketch enables it again after reset.

The SHT45 uses `measureHighPrecision()` every 30 seconds. Its short,
library-required protocol wait is synchronous; scheduling, retries, publishing,
RTC alarms, TCS acquisition, WiFi, MQTT, and OTA use `millis()` state
machines.

SHT45 initialization and measurement failures are published immediately.
Temperature and humidity are published only after a successful current
measurement and use a 90-second MQTT expiry. Home Assistant therefore changes
stale numeric values to unavailable instead of retaining them indefinitely.

TCS liveness is checked from two independent signals:

- a data-ready interrupt must occur within two seconds
- checked reads of the ID and STATUS registers must succeed every five seconds

On failure, the TCS availability entity turns OFF, cached readings are
invalidated, lamp verification is cancelled, and TCS numeric entities expire
after 30 seconds. Reinitialization is attempted every 10 seconds.

RTC communication uses checked raw DS3231 register reads. Failed reads never
publish a fabricated `00:00`. The RTC availability turns OFF, time expires
after 30 seconds, alarms are invalidated, and recovery is retried every 10
seconds. A successful recovery performs NTP synchronization and schedules the
daily alarms again. `lostPower()` is used only as a time-validity indication
after communication has already succeeded.

Daily alarm configuration temporarily detaches D2 and clears the pending ISR
flag before reattaching the falling-edge interrupt. D2 remains only a wake hint:
the sketch reads DS3231 status register `0x0F` once and acts only when A1F or A2F
is set. An interrupt without either flag is printed as
`RTC,interrupt_without_alarm_flag=1` and does not replace the current HA status.

If SHT45, TCS34725, and RTC are all unavailable continuously for 15 seconds,
the sketch treats this as a shared bus/controller failure. It stops `Wire`,
performs the SCL/STOP recovery sequence, starts `Wire` again, and reinitializes
all three modules. This recovery repeats while all modules remain unavailable
and does not require a controller restart.

The shared ArduinoHA device availability remains enabled for MQTT/LWT device
state. Per-module binary sensors report communication health, while
`setExpireAfter()` handles stale numeric and time entities.

## Home Assistant entities

| Object ID | Meaning |
|---|---|
| `terrarium_air_temperature` | Air temperature in degrees Celsius; expires after 90 seconds |
| `terrarium_air_humidity` | Relative humidity in percent; expires after 90 seconds |
| `terrarium_sht45_available` | Current SHT45 communication availability |
| `terrarium_sht45_status` | Initialization or measurement status, including error code |
| `terrarium_light_sensor_available` | TCS34725 communication/data-ready availability |
| Existing TCS measurement entities | Fresh TCS values; expire after 30 seconds |
| `terrarium_rtc_available` | Checked DS3231 communication availability |
| `terrarium_rtc_time` | Checked RTC time in `HH:MM`; expires after 30 seconds |

SHT45 status values include `INITIALIZING`, `READY`, `OK`,
`INIT_ERROR_<code>`, `READ_ERROR_<code>`, and `I2C_BUS_STUCK`.

## Expected Serial output

Serial remains optional and is never required for boot. Useful diagnostics
include lines similar to:

    I2C,startup_grace_ms=20000
    SHT45,status=INITIALIZING
    SHT45,serial_number=123456789
    SHT45,status=READY
    SHT45,status=OK
    SHT45,temperature_c=24.1,humidity_percent=63.7
    TCS,health,id=0x44,status=0x11
    RTC,available=ON

Errors name the affected operation and status. After a watchdog reset, boot and
the OTA rescue window start again even when Serial is not connected.

## Compile and OTA upload

Compile Test 7:

    $env:SKETCH = "sketches/system-tests/07_ha-sht45-integration"
    .\scripts\check-arduino.ps1

Find the OTA uploader installed with the Arduino SAMD core:

    Get-ChildItem "$env:LOCALAPPDATA\Arduino15" -Recurse -Filter arduinoOTA.exe

If `AUTOTERRA_ARDUINO_HOME` points to the shared AutoTerra toolchain, search
there instead:

    Get-ChildItem $env:AUTOTERRA_ARDUINO_HOME -Recurse -Filter arduinoOTA.exe

Upload the compiled binary using the discovered executable path:

    & "<path-to-arduinoOTA.exe>" -address <ota-host-or-ip> -port 65280 -username arduino -password "<ota-password>" -sketch ".build\sketches_system-tests_07_ha-sht45-integration\07_ha-sht45-integration.ino.bin" -upload /sketch -b

Use the OTA hostname from `Credentials.h`, or the Nano's IP address if hostname
resolution is unavailable.

Version `7r3` retains the `7r2` OTA fix: the watchdog stays disabled while
ArduinoOTA copies the staged image into executable flash. It additionally
filters RTC interrupts without alarm flags and restarts the complete I2C
subsystem after a sustained all-module outage. A board running an older build
that no longer services OTA may still require one USB upload of `7r3`.

## Validation checklist

- After boot, OTA is reachable during the 20-second I2C startup grace period.
- Home Assistant discovers the SHT45, TCS availability, and RTC availability
  entities.
- Temperature and humidity are plausible and refresh every 60 seconds.
- `SHT45 Available` is ON and status becomes `OK`.
- Booting without the SHT45 keeps WiFi, MQTT, and OTA reachable.
- Disconnecting the SHT45 turns availability OFF; temperature and humidity
  become unavailable within 90 seconds.
- Reconnecting the SHT45 recovers and publishes fresh values.
- Disconnecting the TCS turns its availability OFF within about two seconds;
  its measurements become unavailable within 30 seconds and recover after
  reconnect.
- Disconnecting the RTC does not publish `00:00`; RTC availability turns OFF
  and time becomes unavailable within 30 seconds.
- Reconnecting the RTC performs NTP synchronization and rearms both daily
  alarms.
- A forced stuck-bus or stalled-transaction test causes a watchdog restart and
  again exposes the 20-second OTA rescue window.
- Stopping and restarting MQTT does not change RTC status unless a real DS3231
  A1F/A2F alarm flag is present.
- Repeated single-module disconnect tests may make all I2C modules unavailable;
  after 15 seconds the complete bus recovers without restarting the Nano.
- MQTT reconnect republishes all current availability, status, and valid values.
- The 07:00 ON and 15:00 OFF lamp transitions still verify successfully.
- OTA upload succeeds with the watchdog-enabled sketch and Serial detached.
