# HA local RGBW fade test
Compatibility revision 14r3 keeps D11 permanently LOW. Historical pump
entities and actuation are disabled; PumpSafety moves to System Test 21.

Test 14 keeps every validated Test 13 sensor, actuator, MQTT, OTA, queue, and
manual IR function. It adds a RAM-only RGBW state model and local fades driven
by the lamp's relative channel commands.

Light modes, schedules that request fades, EEPROM fade recovery, and persistent
User Preset editing remain deferred to Tests 15 and 16.

## Wiring and safety

No wiring changes are required from Test 13. In particular:

```text
Nano D3 -> 2.2 kohm -> 2N3904 base
2N3904 emitter -> GND
Nano 3V3 -> 120 ohm -> 940 nm IR LED anode
IR LED cathode -> 2N3904 collector
optional 10 kohm base pulldown -> GND
```

All Test 12 sensor, fan, pump, RTC, EEPROM, and I2C wiring remains connected as
documented by the earlier stages. The pump relay still requires safe isolated
mains wiring and an enclosure. Do not test flashing lamp programs around
animals.

## Credentials

The local `Credentials.h` from Test 13 may be copied into this folder. It is
ignored by Git and must not be committed. The root `Credentials.example.h`
remains the field reference.

## Home Assistant entities

The sketch explicitly allocates 58 ArduinoHA entities: the 51 retained Test 13
entities plus these 11 Test 14 entities.

| Object ID | Type | Meaning |
|---|---|---|
| `terrarium_light_rgbw_model` | Sensor | Current internal model as `R,G,B,W` or `UNKNOWN` |
| `terrarium_fade_target_red` | Number | Red target, 0..10 |
| `terrarium_fade_target_green` | Number | Green target, 0..10 |
| `terrarium_fade_target_blue` | Number | Blue target, 0..10 |
| `terrarium_fade_target_white` | Number | White target, 0..10 |
| `terrarium_fade_duration_seconds` | Number | Requested fade duration, 1..600 s |
| `terrarium_fade_start` | Button | Start a fade from the known model to the target |
| `terrarium_fade_cancel` | Button | Stop the fade at its current modeled state |
| `terrarium_fade_active` | Binary sensor | Local fade scheduler is active |
| `terrarium_fade_progress` | Sensor | Sent relative steps as percent of all required steps |
| `terrarium_fade_status` | Sensor | Model/fade state and rejection reason |

The four target numbers, duration, and Start/Cancel buttons are test controls.
They do not replace the preset- and schedule-based production interface.

## Expected and actual power state

`Lamp Expected State` remains owned by the 07:00/15:00 schedule path. Manual IR
commands and Test 14 fades never change it.

Manual power-toggle verification changes only `Lamp Actual State`. An RGBW fade
uses a separate internal commanded power state. TCS verification remains
opportunistic: a clear brightness jump updates Actual, but a missing jump never
blocks or aborts a controller-owned fade.

When a fade target is exactly `0,0,0,0`, the final relative minus command is
replaced by POWER while one channel remains at step 1. The lamp powers off and
the internal RGBW model retains that last latent step. A later nonzero fade
toggles the lamp on, waits only the normal 200 ms IR command interval, and
continues from the retained value. Expected remains schedule-owned throughout.

## Establishing the RGBW model

The lamp has no RGBW return channel. After every controller restart the model
is therefore `UNKNOWN`. Before starting a fade:

1. Use the retained manual `POWER` command until `Lamp Actual State` is `ON`.
2. Select and send a known static command, preferably `WHITE`.
3. Confirm that `Light RGBW Model` becomes `0,0,0,10`.
4. Set the four targets and duration, then press `Start Local Fade`.

Static commands synchronize the model only while Actual is known `ON`. Commands
other than SUN are ignored by the real lamp while it is powered off, so the
sketch refuses to claim a synchronized model in that state.

The following commands establish a known model:

| Command | Modeled RGBW |
|---|---|
| P1 / P2 / P3 / P4 | `1,1,1,4` / `1,3,1,6` / `1,4,1,8` / `0,1,2,1` |
| RED | `10,0,0,0` |
| LIGHT_BLUE | `3,3,10,0` |
| PURPLE | `10,0,10,0` |
| WHITE | `0,0,0,10` |
| YELLOW | `10,10,3,0` |
| BLUE | `0,0,10,0` |

The datasheet's 25% channels are modeled as step 3 by nearest-step, half-up
rounding. This introduces a known 5 percentage-point approximation. Test 14
must determine whether that approximation remains useful after relative
commands; `WHITE` and `BLUE` avoid the fractional starting point entirely.

Relative R/G/B/W commands update a known model and clamp at 0/10. Power toggle,
SUN, START/PAUSE, moon, cloud, storm, and color-cycle commands invalidate the
model because their final RGBW state is not safely known. The controlled
fade-terminal OFF and fade-start ON toggles are the exception: their direction
is known and they intentionally retain the latent RGBW model.

## Fade scheduler

At fade start the sketch snapshots both start and target states. Later target
slider changes affect only the next fade.

The scheduler:

- calculates the sum of all required channel steps, at most 40,
- distributes each channel's steps across the fade duration,
- queues at most one fade command at a time,
- uses the validated 200 ms IR transport spacing,
- never calls `delay()`,
- reports progress after each transmitted step,
- replaces the last step of an exact all-zero target with POWER,
- completes only after the last relative or POWER command was transmitted.

If the requested duration is shorter than `step count * 200 ms`, the effective
duration is extended to that transport minimum. Manual IR, the queue test, or a
scheduled RTC power action cancels the fade and removes an unsent fade step.
The model remains at the last command that was actually transmitted. A fade
cannot power off a lamp that is already at powered-on RGBW zero because POWER
would set all channels to 10; that exceptional state reports
`ZERO_STATE_CANNOT_TOGGLE_OFF` instead.

MQTT reconnect republishes the current model, target, progress, and status but
does not send IR or restart a fade. The fade itself continues locally while
MQTT is unavailable. OTA, sensors, fan control, and pump safety continue to run
between the short NEC transmissions.

## Fade statuses

| Status | Meaning |
|---|---|
| `MODEL_UNKNOWN` | No usable RGBW baseline exists |
| `MODEL_SYNCED` | Static command established a model |
| `MODEL_UPDATED` | Manual relative command updated the model |
| `RUNNING` | Fade is active |
| `COMPLETE` | Target reached |
| `POWERING_ON` / `POWERING_OFF` | Controlled toggle is queued or settling |
| `COMPLETE_OFF` | Terminal POWER command was transmitted; latent RGBW model retained |
| `ALREADY_OFF` | All-zero target requested while commanded power was already OFF |
| `ALREADY_AT_TARGET` | Start and target were equal |
| `CANCELLED` / `IDLE` | Cancel button result |
| `CANCELLED_BY_MANUAL_IR` | Manual command interrupted the fade |
| `CANCELLED_BY_QUEUE_TEST` | Queue test interrupted the fade |
| `CANCELLED_BY_SCHEDULE` | RTC power action interrupted the fade |
| `QUEUE_BUSY` | Non-fade commands were already queued at Start |
| `POWER_STATE_UNKNOWN` | No safe controller-owned toggle direction is known |
| `ZERO_STATE_CANNOT_TOGGLE_OFF` | Lamp is powered on at exact RGBW zero |
| `POWER_ON_QUEUE_FAILED` / `POWER_OFF_QUEUE_FAILED` | Controlled toggle could not be queued |
| `COMMAND_IGNORED_LAMP_OFF` | Command cannot affect the powered-off lamp |
| `MODEL_UNKNOWN_*` | Power, dynamic program, relative command, or lamp certainty invalidated the model |
| `FADE_ABORTED_*` | A required state became unusable during a fade |
| `FADE_MODEL_MISMATCH` | Internal progress no longer matched the target path |

## Expected Serial output

Serial starts at 115200 baud, is optional, and never gates boot. Typical lines:

```text
AutoTerra hardware test 14: local RGBW fades
IR,protocol=NEC,address=0x4,command=0x58,name=COLOR_WHITE,repeats=0,queue_depth=0
FADE,status=MODEL_SYNCED
FADE,start=0,0,0,10,target=10,0,0,0,steps=20,effective_duration_ms=20000
FADE,status=RUNNING
STATUS,uptime_s=120,...,rgbw_model=4,0,0,6,commanded_power=ON,fade_active=1,fade_status=RUNNING
FADE,status=COMPLETE_OFF
```

## Compile and OTA upload

Compile:

```powershell
$env:SKETCH = "sketches/system-tests/14_ha-light-fade"
.\scripts\check-arduino.ps1
```

Find `arduinoOTA.exe` in the installed Arduino SAMD platform:

```powershell
Get-ChildItem "$env:LOCALAPPDATA\Arduino15\packages\arduino\tools\arduinoOTA" -Recurse -Filter arduinoOTA.exe
```

When `AUTOTERRA_ARDUINO_HOME` points to the shared repository toolchain, search
there instead:

```powershell
Get-ChildItem "$env:AUTOTERRA_ARDUINO_HOME" -Recurse -Filter arduinoOTA.exe
```

Upload:

```powershell
& "<path-to-arduinoOTA.exe>" -address <ota-host-or-ip> -port 65280 -username arduino -password "<ota-password>" -sketch ".build\sketches_system-tests_14_ha-light-fade\14_ha-light-fade.ino.bin" -upload /sketch -b
```

## Validation checklist before Test 15

This checklist passed on the real hardware. Test 14 is accepted as the base for
Test 15.

- Exactly 62 entities are discovered and all retained Test 13 entities work.
- Manual POWER resolves Actual without changing schedule-owned Expected.
- Starting without a known model reports `MODEL_UNKNOWN` and sends nothing.
- Sending WHITE while Actual is ON establishes `0,0,0,10`.
- Single-channel and four-channel fades reach the requested 0..10 targets.
- A fade to `0,0,0,0` replaces its last minus step with POWER, leaves the lamp
  actually off, and retains the one-step RGBW anchor.
- A subsequent nonzero fade toggles on and resumes after 200 ms without waiting
  for TCS verification.
- Missing TCS detection leaves Actual UNKNOWN but does not stop either fade.
- Starting a fade with unknown commanded power sends nothing.
- Progress increases only after actual IR transmissions and ends at 100%.
- A too-short requested duration is extended to the 200 ms per-step minimum.
- Cancel stops at the last transmitted modeled state without a trailing step.
- Manual IR and the queue test cancel an active fade before their own command.
- MQTT reconnect republishes without restarting the fade or sending IR.
- MQTT outage does not stop an already running local fade.
- OTA remains reachable during a long fade.
- Pump, fan, EEPROM, RTC, water, NTC, SHT45, and TCS behavior remains intact.
- A brief UNKNOWN between any recognized noncritical levels does not interrupt
  the pump, while NO_LIQUID and complete signal loss still stop normal
  operation immediately.
