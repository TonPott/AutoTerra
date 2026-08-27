# HA light modes and schedule test
Compatibility revision 15r2 keeps D11 permanently LOW. Historical pump
entities and actuation are disabled; PumpSafety moves to System Test 21.

Test 15 keeps the validated Test 14 RGBW model, local fade engine, IR queue,
sensors, fans, EEPROM, D11-safe compatibility, MQTT, and OTA behavior. It adds the three
light modes, a configurable two-event stand-alone schedule, a test-only Home
Assistant schedule trigger, and observable manual override behavior.

Persistent User Preset editing, fade restart recovery, and time fallback remain
deferred to Test 16.

## Wiring and safety

No wiring changes are required from Test 14. The IR output remains:

```text
Nano D3 -> 2.2 kohm -> 2N3904 base
2N3904 emitter -> GND
Nano 3V3 -> 120 ohm -> 940 nm IR LED anode
IR LED cathode -> 2N3904 collector
optional 10 kohm base pulldown -> GND
```

The DS3231 alarm output remains on D2, TCS34725 INT on A7, and the pump relay
command on D11. All earlier sensor and fan wiring remains connected. The relay
still requires isolated mains wiring, a suitable enclosure, and strain relief.
Do not run flashing dynamic lamp programs around animals.

## Credentials

Copy the validated local `Credentials.h` into this folder. It is ignored by Git
and must not be committed. The root `Credentials.example.h` remains the field
reference.

## Home Assistant entities

The sketch explicitly allocates exactly 68 ArduinoHA entities. It removes the
seven raw Test 14 target/duration/start/cancel controls, retains the four fade
diagnostics, and adds these 13 mode and schedule entities:

| Object ID | Type | Persistence | Meaning |
|---|---|---|---|
| `terrarium_light_mode` | Select | EEPROM | `MANUAL`, `STANDALONE`, or `HA_SCHEDULE` |
| `terrarium_standalone_day_time_hour` | Number | EEPROM | Day event hour, 0..23 |
| `terrarium_standalone_day_time_minute` | Number | EEPROM | Day event minute, 0..59 |
| `terrarium_standalone_night_time_hour` | Number | EEPROM | Night event hour, 0..23 |
| `terrarium_standalone_night_time_minute` | Number | EEPROM | Night event minute, 0..59 |
| `terrarium_standalone_day_preset` | Select | EEPROM | Day target preset |
| `terrarium_standalone_night_preset` | Select | EEPROM | Night target preset |
| `terrarium_standalone_fade_duration` | Number | EEPROM | Shared stand-alone duration, 0..600 s |
| `terrarium_ha_schedule_target_preset` | Select | RAM | Prepared HA target preset |
| `terrarium_ha_schedule_fade_duration` | Number | RAM | Prepared HA duration, 0..600 s |
| `terrarium_ha_schedule_trigger_now` | Button | No | Test-only atomic trigger using RTC time |
| `terrarium_light_schedule_status` | Sensor | Runtime | Last accepted or rejected schedule action |
| `terrarium_light_manual_override` | Binary sensor | No | Manual action is active until an accepted schedule trigger |

The preset selects offer P1-P4, all factory presets, and OFF. The ArduinoHA
option string remains below the library's 255-byte parser limit.

## Mode behavior

### MANUAL

- DS3231 schedule alarms are disabled.
- Manual IR remains available.
- Entering the mode cancels an active schedule fade but sends no new IR command.

### STANDALONE

- Alarm1 is programmed for the next configured day time.
- Alarm2 is programmed for the next configured night time.
- Alarm dates are rearmed after every interrupt, including across day changes.
- Equal day and night times are rejected as `REJECTED_EQUAL_TIMES`.
- For Test 15 only, entering STANDALONE immediately reconciles the current RTC
  time to the active day/night interval and attempts that target.

Production behavior is intentionally different: changing into STANDALONE does
not alter the lamp immediately; the next scheduled event takes control. This
test-only immediate reconciliation makes both intervals practical to validate.

### HA_SCHEDULE

- The target and duration controls only prepare values.
- `HA Schedule Trigger Now` reads the current RTC timestamp and atomically starts
  the prepared action only while this mode is selected.
- The production timestamp input remains deferred; this button is test-only.

## Target handling

- Static P1-P4 and fixed color presets use the local fade engine when duration
  is greater than zero. Known power and RGBW state are required.
- A zero-second static target is sent directly and establishes its known model.
- Moon, cloud, storm, SUN, and CYCLE are sent directly. Duration is ignored and
  the RGBW model becomes unknown.
- A dynamic target requires known power. If power is known OFF, POWER is queued
  first and the target follows after the normal 200 ms IR interval.
- OFF with a known nonzero RGBW model and positive duration uses the validated
  fade-to-zero terminal POWER path.
- OFF otherwise sends POWER directly when power is known ON. It does nothing
  when power is already known OFF.
- Unknown required state rejects the action without sending IR.

SUN leaves expected power as UNKNOWN because the real program can run in either
direction. Other accepted non-OFF schedule targets set expected power to ON;
OFF sets it to OFF. Manual IR never rewrites schedule-owned expected state.

## Manual override

Sending a manual IR command or the retained queue test while STANDALONE or
HA_SCHEDULE is active:

1. cancels any active or queued fade command,
2. sets `Light Manual Override` ON,
3. leaves that state active until a later schedule action is accepted.

A rejected trigger does not clear the override because it did not regain
control of the lamp. Mode changes clear the diagnostic flag and stop old
schedule activity.

## EEPROM behavior

Test 15 uses config blob version 3. Version 2 is deliberately not migrated, so
the first boot with the new sketch reports invalid/default config and loads:

```text
light mode: MANUAL
day:        07:00, P2
night:      15:00, OFF
fade:       60 seconds
```

The existing runtime blob remains version 2, so runtime accounting is not tied
to the config schema change. This hardware test writes each HA configuration
change immediately so write failures are visible. Production firmware retains
the documented 10-minute dirty-config batching policy.

## Schedule status values

Representative values include:

| Status | Meaning |
|---|---|
| `MANUAL_IDLE` / `HA_SCHEDULE_IDLE` | Mode entered without sending IR |
| `STANDALONE_DAY_RECONCILED` | Test-only mode-entry day target accepted |
| `STANDALONE_NIGHT_RECONCILED` | Test-only mode-entry night target accepted |
| `STANDALONE_DAY_ACCEPTED` | Alarm1 target accepted |
| `STANDALONE_NIGHT_ACCEPTED` | Alarm2 target accepted |
| `HA_TRIGGER_ACCEPTED` | Test button target accepted |
| `REJECTED_WRONG_MODE` | HA test trigger used outside HA_SCHEDULE |
| `REJECTED_POWER_UNKNOWN` | Required power direction is unknown |
| `REJECTED_RGBW_UNKNOWN` | Static fade has no usable RGBW start model |
| `REJECTED_QUEUE_BUSY` / `REJECTED_QUEUE_FULL` | IR queue cannot accept the action |
| `REJECTED_EQUAL_TIMES` | Stand-alone day and night times are identical |
| `REJECTED_RTC_UNAVAILABLE` | Trigger timestamp/current interval cannot be read |

Fade-specific progress and failure details remain in `Fade Status`; transmission
details remain in `IR Send Status`.

## Water-level transition behavior

Any short signal-present UNKNOWN interval between recognized noncritical levels
retains the previously confirmed pump permission for at most three measurement
windows. This is not specific to Level 2 -> Level 1. NO_LIQUID and complete
signal loss still remove normal pump permission immediately; persistent
unclassified input expires after about six seconds.

## Expected Serial output

Serial starts at 115200 baud, waits only briefly, and never gates boot:

```text
AutoTerra hardware test 15: light modes and schedules
LIGHT_SCHEDULE,status=STANDALONE_DAY_RECONCILED
IR,protocol=NEC,address=0x4,command=0x1D,name=USER_PRESET_2,repeats=0,queue_depth=0
LIGHT_SCHEDULE,ha_trigger_epoch=...
STATUS,...,light_mode=HA_SCHEDULE,schedule_status=HA_TRIGGER_ACCEPTED,manual_override=0
```

## Compile and OTA upload

Compile from the repository root:

```powershell
$env:SKETCH = "sketches/system-tests/15_ha-light-modes"
.\scripts\check-arduino.ps1
```

Find `arduinoOTA.exe` in the shared toolchain:

```powershell
Get-ChildItem "$env:AUTOTERRA_ARDUINO_HOME" -Recurse -Filter arduinoOTA.exe
```

If that variable is unset, the default shared location is normally below:

```powershell
Get-ChildItem "$env:LOCALAPPDATA\AutoTerra\arduino-cli" -Recurse -Filter arduinoOTA.exe
```

Upload the generated binary:

```powershell
& "<path-to-arduinoOTA.exe>" -address <ota-host-or-ip> -port 65280 -username arduino -password "<ota-password>" -sketch ".build\sketches_system-tests_15_ha-light-modes\15_ha-light-modes.ino.bin" -upload /sketch -b
```

## Validation checklist before Test 16

- Exactly 68 entities are discovered; the seven raw Test 14 controls disappear.
- Version 2 config is rejected and the documented version 3 defaults load.
- Every mode and stand-alone setting survives restart after being changed.
- MANUAL and HA_SCHEDULE mode entry send no IR command.
- Entering STANDALONE performs the documented Test-15-only current-period action.
- Day/night alarms rearm correctly, including a schedule that crosses midnight.
- Equal day/night times are rejected without an IR command.
- Static positive-duration targets fade; duration zero sends directly.
- Dynamic presets send directly and ignore duration.
- OFF works after both static and dynamic targets using the available known state.
- Missing required power/RGBW state rejects safely without sending IR.
- The HA trigger works only in HA_SCHEDULE.
- Manual commands cancel fades and set override; only an accepted trigger clears it.
- MQTT reconnect republishes all mode/schedule state without sending IR.
- OTA remains reachable during stand-alone schedules and active fades.
- Any noncritical-level transition through brief UNKNOWN keeps the pump running;
  NO_LIQUID and complete signal loss still stop normal operation immediately.
- All retained Test 14 sensors, fan, EEPROM, pump, RTC, IR, queue, and fade
  diagnostics continue to work.
