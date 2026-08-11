# Test 17: Local light schedule and monitoring

Sketch identity: `17_ha-local-schedule-monitor.ino - 17r3`

This reduced integration test runs two daily lamp events locally on the Nano 33
IoT and publishes the essential terrarium measurements to Home Assistant. It is
not cumulative Test 16: fan control, pump control, fades, calibration, and manual
IR controls are deliberately absent.

WiFi, MQTT, and Home Assistant are optional at runtime. The stored configuration,
a valid DS3231 time, its two alarm outputs, and the local IR queue are sufficient
to operate the schedule. A broker outage or complete WiFi outage therefore does
not block, cancel, repeat, or reset a lamp event.

## Safety and wiring

Use the established AutoTerra wiring and common ground.

| Function | Nano 33 IoT pin | Test behavior |
|---|---|---|
| DS3231 / AT24C32 / TCS34725 / SHT45 I2C | A4 SDA / A5 SCL | 3.3 V I2C bus |
| DS3231 INT/SQW | D2 | active-LOW RTC alarm interrupt |
| IR LED driver | D3 | NEC transmitter, LOW while idle |
| TCS34725 LED | D4 | always LOW, module LED off |
| Fan PWM driver | D6 | always HIGH, effective fan output 0% through the inverting stage |
| Pump relay | D11 | always LOW; relay is not connected for this test |
| NTC divider | A0 | validated 8.2 kOhm / 10 kOhm B3950 circuit |
| Water-level frequency | A1 | falling-edge pulse input, 2 s windows |
| TCS34725 INT | A7 | active-LOW, `INPUT_PULLUP`, falling-edge ISR |

D6 is set HIGH and D11, D4, and D3 are set LOW before Serial, WiFi, or I2C is
started. Setup waits only for the configured short Serial grace period and never
requires an attached USB serial port.

Mains wiring and the pump relay remain outside this sketch. Do not connect a
relay coil directly to a Nano GPIO.

## Credentials and separate HA device

Copy a validated local `Credentials.h` into this folder. It remains ignored by
Git. Without it the sketch compiles against `../../../Credentials.example.h`,
but placeholder credentials will not connect.

Home Assistant discovery uses the fixed device ID
`autoterra_local_schedule_monitor` and device name
`AutoTerra Local Schedule Monitor`. It does not reuse the Test 15 or Test 16
device. ArduinoHA does not remove retained discovery records from older tests;
remove obsolete devices separately in Home Assistant or MQTT when needed.

## Home Assistant entities

`HAMqtt` is constructed with an explicit capacity of exactly 25 entities.

| Group | Entities | Count |
|---|---|---:|
| Event 1 | hour, minute, preset | 3 |
| Event 2 | hour, minute, preset | 3 |
| Schedule | Light Schedule Status | 1 |
| Environment | Air Temperature, Air Humidity, Water Temperature, Water Level | 4 |
| TCS raw data | Raw Red, Green, Blue, Clear | 4 |
| I2C diagnostics | status and I2C Error Count for TCS34725, SHT45, DS3231, AT24C32 | 8 |
| Runtime | Uptime, Sketch Identity | 2 |
| Total | | 25 |

The preset selections are:

`P1`, `P2`, `P3`, `P4`, `MOON1`, `MOON2`, `MOON3`, `SUN`, `CLOUD1`,
`CLOUD2`, `CLOUD3`, `CLOUD4`, `STORM1`, `STORM2`, `STORM3`, `CYCLE`,
`RED`, `LIGHT_BLUE`, `PURPLE`, `WHITE`, `YELLOW`, `BLUE`, and `OFF`.

Valid measurements are republished every 60 seconds. Numeric values use forced
publication; the text water level is also republished by `HASensor`. Numeric
measurement discovery uses `expire_after: 150`. Stale or invalid numeric values
are not resent. A complete water-level signal loss publishes `UNKNOWN` immediately; other
unclassified frequencies also resolve to `UNKNOWN`.

Uptime is an unbounded `h:mm` string. Sketch Identity is sent once after every
MQTT connection, including a reconnect, and is not periodically republished.
A reconnect republishes the current controls, statuses, counters, and valid
measurements but never enqueues an IR command.

## Schedule behavior

Safe defaults are event 1 at `07:00` with `P2` and event 2 at `15:00` with
`OFF`. Both times may be in any order across midnight. Equal times are rejected;
the previous RAM configuration and already programmed alarms remain active.

Each event is programmed as a date-specific DS3231 alarm. After an interrupt,
both flags are checked and the next occurrence of both events is programmed. If
both flags are set, the most recently due stored target is selected. Presets are
sent directly without a fade. The IR FIFO uses at least 200 ms between NEC
commands, address `0x04`, command repeats `0`.

Revision 17r2 clears both the volatile RTC flag and the Nano 33 IoT EIC pending
flag for D2/EXTINT10 before every reattach. This prevents a stale SAMD interrupt
from appearing immediately after NTP synchronization or daily alarm rearming.
A D2 event without DS3231 A1F/A2F is now written to Serial only and never
replaces the last meaningful DS3231 status in Home Assistant.
Revision 17r2 also formats unlimited-hour uptime without relying on unsupported
64-bit printf conversion.

Revision 17r3 clears both the volatile TCS pending flag and the Nano 33 IoT EIC
pending flag for A7/EXTINT3 after a checked sensor-interrupt clear. An isolated
`AVALID=1`/`AINT=0` read is therefore treated as an already-cleared duplicate
edge from the same integration cycle and discarded without changing the HA
status. Missing `AVALID` remains a failed-cycle candidate, but only three
consecutive semantic failures change availability and HA status. Transport errors
remain immediate error conditions.

Boot never changes the lamp. The first alarm after boot takes control. A valid
stored RTC time is used without network access. When WiFi is available, NTP
synchronizes the RTC at boot and every 24 hours using the server from
`Credentials.h`. This test intentionally applies fixed UTC+02:00 and does not
perform automatic daylight-saving changes.

### Unknown lamp power state

The internally known power state starts as `UNKNOWN`. At the first event the
sketch uses this non-blocking sequence:

1. retain a fresh TCS Clear baseline,
2. send one POWER probe,
3. wait at least 3 seconds for a new interrupt-driven TCS sample,
4. accept a signed Clear change of at least 20% of the baseline and at least 100
   counts as a clear ON/OFF direction,
5. execute the requested target from the detected post-probe state.

The probe times out after 10 seconds. If TCS data is unavailable or remains
ambiguous, `POWER -> SUN` establishes a known ON state from either possible
starting state. A non-OFF target is then sent; OFF adds one final POWER command.
This fallback depends on the lamp behavior validated in Test 13. All steps are
queued and leave OTA, MQTT, sensors, and the main loop serviceable.

## Persistence

The sketch reads and writes the existing Test 15 config blob version 3 at EEPROM
address `0x0000`. It updates only light mode, both schedule times, and both
schedule presets. The unused fan, pump, and compatibility fade fields remain in
the blob and are passed through unchanged.

A valid v3 blob is loaded at boot. An older, malformed, out-of-range, or
equal-time blob loads the complete safe defaults. HA changes are applied to RAM,
alarms are reprogrammed, and the current blob is written immediately. If the
write fails, RAM and the new alarms remain active and Light Schedule Status is
`CONFIG_APPLIED_RAM_ONLY`. On EEPROM recovery the current RAM configuration is
written back. Immediate writes are intentional for this hardware test; the
production design retains dirty batching.

## Status values

Light Schedule Status can report:

- `STARTING`, `CONFIG_SAVED`, `CONFIG_SAVED_WAITING_FOR_RTC`,
  `CONFIG_SAVED_ALARM_ERROR`, `CONFIG_APPLIED_RAM_ONLY`
- `REJECTED_NOT_READY`, `REJECTED_EQUAL_TIMES`, `REJECTED_INVALID_PRESET`,
  `REJECTED_UNKNOWN_CONTROL`, `EVENT_REJECTED_BUSY`, `IR_QUEUE_FULL`
- `POWER_PROBE_QUEUED`, `POWER_PROBE_WAITING`,
  `POWER_PROBE_DETECTED_ON`, `POWER_PROBE_DETECTED_OFF`,
  `POWER_SUN_FALLBACK`
- `EVENT_1_APPLIED`, `EVENT_2_APPLIED`

TCS34725 Status can report:

- `STARTING`, `OK`, `RECOVERY`, `BUS_RECOVERY`, `BUS_START_ERROR`
- `ADDRESS_MISSING`, `ID_READ_ERROR`, `DEVICE_ID_INVALID`,
  `LIBRARY_BEGIN_ERROR`, `PERS_WRITE_ERROR`, `ENABLE_READ_ERROR`,
  `INTERRUPT_ENABLE_ERROR`, `INTERRUPT_UNAVAILABLE`
- `SAMPLE_READ_ERROR`, `SAMPLE_AVALID_MISSING`, `INTERRUPT_CLEAR_ERROR`,
  `STALE_STATUS_READ_ERROR`, `DATA_STALE`

SHT45 Status can report:

- `STARTING`, `OK`, `RECOVERY`, `BUS_RECOVERY`, `BUS_START_ERROR`
- `ADDRESS_MISSING`, `RESET_ERROR`, `SERIAL_READ_ERROR`,
  `MEASUREMENT_ERROR`, `MEASUREMENT_INVALID`

DS3231 Status can report:

- `STARTING`, `WAITING_FOR_ALARMS`, `NTP_REQUEST_SENT`, `NTP_TIMEOUT`,
  `NTP_REQUEST_FAILED`, `NTP_SYNCED_WAITING_FOR_ALARMS`,
  `TIME_INVALID_WAITING_FOR_NTP`
- `RECOVERY`, `BUS_RECOVERY`, `BUS_START_ERROR`, `ADDRESS_MISSING`,
  `BEGIN_ERROR`, `TIME_READ_ERROR`, `HEALTH_READ_ERROR`, `NTP_VERIFY_ERROR`
- `INTERRUPT_UNAVAILABLE`, `INTERRUPT_STUCK_LOW`, `ALARM_STATUS_READ_ERROR`,
  `ALARM_WRITE_ERROR`, `ALARM_REARM_ERROR`, `NTP_OK_ALARM_ERROR`,
  `BOTH_ALARMS_MOST_RECENT_SELECTED`

AT24C32 Status can report:

- `STARTING`, `CONFIG_LOADED`, `CONFIG_SAVED`, `RECOVERED_CONFIG_SAVED`,
  `CONFIG_INVALID_DEFAULTS`, `DEFAULTS_RAM_ONLY`
- `RECOVERY`, `BUS_RECOVERY`, `BUS_START_ERROR`, `ADDRESS_MISSING`,
  `BEGIN_ERROR`, `CONFIG_READ_ERROR`, `CONFIG_WRITE_ERROR`

Each I2C Error Count increments only when an actual address, transport,
register, library operation, or device transaction fails. A semantic TCS flag
or stale-data failure can change status without incrementing the bus error
counter. Counts are monotonic during one boot and are not persisted.

## Startup and recovery

The output pins and network state machines start first. I2C initialization begins
as soon as OTA and MQTT have been started, or after 20 seconds even if WiFi or
the broker is unavailable. This deadline is what permits autonomous offline
schedule operation.

Each unavailable I2C device retries every 10 seconds. If all four devices are
unavailable together, the sketch detaches their interrupts, pulses SCL up to
nine times, emits a STOP condition, restarts Wire, and reinitializes each device.
Hot-plugging I2C remains a stress test rather than a supported electrical use.

MQTT is hard-reinitialized after 60 seconds of unsuccessful reconnect while
WiFi remains connected. WiFi and OTA are left running, and the RTC schedule and
IR queue are untouched. The SAMD watchdog is approximately 32 seconds and is
disabled during OTA flash application.

## Compile

```powershell
$env:SKETCH = "sketches/system-tests/17_ha-local-schedule-monitor"
.\scripts\check-arduino.ps1
```

## OTA upload on Windows

Locate the newest installed `arduinoOTA.exe`:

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
    throw "arduinoOTA.exe not found. Run scripts/setup-arduino.ps1 once."
}
```

Upload the compiled binary:

```powershell
$DeviceIp = "192.168.1.123"
$OtaPassword = "your-ota-password"
$Binary = ".build\sketches_system-tests_17_ha-local-schedule-monitor\17_ha-local-schedule-monitor.ino.bin"

& $ArduinoOta `
    -address $DeviceIp `
    -port 65280 `
    -username arduino `
    -password $OtaPassword `
    -sketch $Binary `
    -upload /sketch `
    -b
```

The installed Arduino15 tool may report `Error flashing the sketch` after its
fixed timeout even when flashing completes. Wait for the board to restart, then
verify Sketch Identity and renewed OTA/MQTT reachability before repeating an
upload.

## Validation checklist

- [ ] Exactly 25 entities appear under the separate HA device.
- [ ] D6 remains HIGH/effective 0%, D11 LOW, D4 LOW, and D3 LOW while idle.
- [ ] Boot with WiFi and MQTT unavailable still loads EEPROM and arms both RTC alarms after no more than 20 seconds.
- [ ] Restoring WiFi/MQTT republishes state and Sketch Identity without sending IR.
- [ ] Event 1 and event 2 work in normal order, reverse order, and across midnight.
- [ ] NTP sync and each alarm rearm produce no `INTERRUPT_WITHOUT_ALARM_FLAG` HA status.
- [ ] Equal event times are rejected and the prior alarms continue to run.
- [ ] P1-P4, static colors, dynamic presets, and OFF execute directly.
- [ ] Unknown power succeeds once through TCS direction detection.
- [ ] Missing or ambiguous TCS data reaches the POWER-SUN fallback and the requested final state.
- [ ] A broker outage during an alarm or IR sequence does not interrupt the local action.
- [ ] New schedule values survive restart after an immediate EEPROM write.
- [ ] EEPROM write failure reports `CONFIG_APPLIED_RAM_ONLY` while the RAM schedule remains active.
- [ ] TCS34725, SHT45, DS3231, and AT24C32 each report disconnect and recover independently.
- [ ] Device I2C Error Counts increase only for failed operations and never decrease before reboot.
- [ ] Air, water, and RGBC values refresh every minute and expire after missing updates.
- [ ] Water-level signal loss can publish `UNKNOWN` immediately.
- [ ] OTA remains reachable during measurement, power probe, fallback, and IR queue execution.
