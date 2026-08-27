# HA manual IR command queue
Compatibility revision 13r5 keeps D11 permanently LOW. The four historical
pump entities are no longer registered; PumpSafety moves to System Test 21.

Test 13 keeps the validated Test 12 sensor, RTC, fan, EEPROM, pump, MQTT, and
OTA behavior. It replaces the single-slot IR action with the production-shaped
manual command foundation:

- the complete Exo Terra PT2413 NEC command map,
- a 16-entry FIFO queue,
- 200 ms minimum command spacing,
- Home Assistant command selection and send controls,
- queue and send diagnostics,
- the existing TCS directional verification for power toggles.

Fades, the three final light modes, the editable User Preset model, and fade
restart recovery are deliberately deferred. They depend on the command behavior
validated here.

## Wiring and safety

No wiring changes are required from Test 12. The IR output remains:

```text
Nano D3 -> 2.2 kohm -> 2N3904 base
2N3904 emitter -> GND
Nano 3V3 -> 120 ohm -> 940 nm IR LED anode
IR LED cathode -> 2N3904 collector
optional 10 kohm base pulldown -> GND
```

Keep the documented shared ground and power budget. Do not connect the IR LED
directly to D3. Aim it at the lamp receiver and verify transistor and LED pinout
before applying power.

Cloud, thunderstorm, sunrise/sunset, and color-cycle programs may flash or make
large brightness changes. Test them briefly and in a controlled setup, not over
animals that could be stressed by the effects.

## IR transport behavior

Every command uses NEC address `0x04`, repeats `0`. Selecting a command in
Home Assistant does not send it. Pressing `Send Manual IR Command` appends the
selected command to the FIFO.

The loop sends at most one queued command every 200 ms. The NEC frame itself is
a short protocol-required synchronous transmission; there are no blocking retry
loops or command-spacing delays. OTA, MQTT, sensor scheduling, and pump/fan
control are serviced between frames.

The queue holds 16 entries. A command is rejected when it is full; existing
entries are not overwritten and `IR Queue Overflow Count` increments. MQTT
reconnect republishes the current queue diagnostics but never sends another IR
frame by itself. The queue and selected command are RAM-only and reset on
controller restart.

### State handling

The lamp has no return channel:

- scheduled power actions retain their directed ON/OFF expectation and TCS
  verification from Tests 5 and 6,
- a manual power toggle inverts a known `Lamp Actual State`,
- if the actual state is unknown, the TCS brightness direction determines
  whether the toggle produced ON or OFF and updates only actual state,
- manual IR commands never change `Lamp Expected State`; it remains the most
  recent schedule-driven expectation,
- all non-power manual commands set actual state to `UNKNOWN`
  because a sent preset or relative command does not prove the physical RGBW
  state,
- TCS lux and chromaticity remain available for observation, not exact preset
  validation.

Using the original remote independently can therefore make a future internal
RGBW model differ from the lamp. Test 13 intentionally does not create that
model yet.

Hardware validation established additional lamp behavior that Test 14 must
preserve:

- Power OFF and RGBW `0,0,0,0` are distinct states.
- While Power is OFF, the lamp ignores every tested command except `SUN`.
- At RGBW `0,0,0,0`, the lamp is dark but remains responsive to commands.
- A power toggle from RGBW `0,0,0,0` sets all four channels to step 10.
- Minus stops at step 0 and plus stops at step 10 without wrapping.
- `START_PAUSE` pauses every tested dynamic preset and resumes it from the
  paused position.
- TCS direction verification detected green, blue, and white at step 1; red
  required step 2 in the validated setup.

## Command map

The HA select uses short labels to keep the ArduinoHA 2.1.0 select-options
payload below its 255-byte parser limit. `IR Last Command` publishes the full
internal name.

| HA label | Full name | Command | Meaning / recorded model |
|---|---|---:|---|
| `POWER` | `POWER_TOGGLE` | `0x40` | Single ON/OFF toggle |
| `START_PAUSE` | `START_PAUSE` | `0x44` | Start/pause dynamic program |
| `R-` / `R+` | `RED_MINUS` / `RED_PLUS` | `0x50` / `0x54` | Red channel, one 10% step |
| `G-` / `G+` | `GREEN_MINUS` / `GREEN_PLUS` | `0x51` / `0x55` | Green channel, one 10% step |
| `B-` / `B+` | `BLUE_MINUS` / `BLUE_PLUS` | `0x4D` / `0x49` | Blue channel, one 10% step |
| `W-` / `W+` | `WHITE_MINUS` / `WHITE_PLUS` | `0x4C` / `0x48` | White channel, one 10% step |
| `P1` | `USER_PRESET_1` | `0x1C` | Recorded RGBW 1,1,1,4 |
| `P2` | `USER_PRESET_2` | `0x1D` | Recorded RGBW 1,3,1,6 |
| `P3` | `USER_PRESET_3` | `0x1E` | Recorded RGBW 1,4,1,8 |
| `P4` | `USER_PRESET_4` | `0x1F` | Recorded RGBW 0,1,2,1 |
| `MOON1` | `MOON_LOW` | `0x18` | "Wenig Mond", start RGBW 0,0,9,0 |
| `MOON2` | `MOON_HALF` | `0x19` | "Halb Mond", start RGBW 0,0,4,0 |
| `MOON3` | `MOON_HIGH` | `0x1A` | "Viel Mond", start RGBW 0,0,10,1 |
| `SUN` | `SUNRISE_SUNSET` | `0x1B` | Dynamic off-to-all or all-to-off fade |
| `CLOUD1` | `CLOUDS_LIGHT` | `0x14` | Start RGBW 0,3,10,5 |
| `CLOUD2` | `CLOUDS_MEDIUM` | `0x15` | Start RGBW 0,4,10,5 |
| `CLOUD3` | `CLOUDS_HEAVY` | `0x16` | Start RGBW 0,5,10,10 |
| `CLOUD4` | `CLOUDS_MAX` | `0x17` | Start RGBW 7,0,0,10 |
| `STORM1` | `THUNDER_STRONG` | `0x10` | Start RGBW 0,0,3,2 |
| `STORM2` | `THUNDER_LIGHT` | `0x11` | Start RGBW 0,0,3,1 |
| `STORM3` | `THUNDER_SUNNY` | `0x12` | Start RGBW 10,0,0,10 |
| `CYCLE` | `COLOR_CYCLE` | `0x13` | Dynamic RGB cycle, white off |
| `RED` | `COLOR_RED` | `0x5C` | Observed RGBW 100%,0%,0%,0% |
| `LIGHT_BLUE` | `COLOR_LIGHT_BLUE` | `0x5D` | Datasheet RGBW 25%,25%,100%,0% |
| `PURPLE` | `COLOR_PURPLE` | `0x41` | Datasheet RGBW 100%,0%,100%,0% |
| `WHITE` | `COLOR_WHITE` | `0x58` | Datasheet RGBW 0%,0%,0%,100% |
| `YELLOW` | `COLOR_YELLOW` | `0x59` | Datasheet RGBW 100%,100%,25%,0% |
| `BLUE` | `COLOR_BLUE` | `0x45` | Datasheet RGBW 0%,0%,100%,0% |

The percentage-based color presets do not all align with the relative 10% channel
steps. Test 14 must define approximation behavior rather than pretending that a
25% channel can be reached exactly with the plus/minus buttons.

## Queue test sequence

`IR Queue Test Sequence` enqueues these seven commands atomically:

```text
COLOR_WHITE
RED_PLUS
RED_PLUS
RED_PLUS
RED_MINUS
RED_MINUS
RED_MINUS
```

The lamp should move from fixed white through three increasing red steps and
return to white if the observed channel semantics match the dump. Queue depth
returns to zero. Pressing the queue-test button repeatedly before the previous
sequences drain can deliberately exercise `QUEUE_FULL`.

## Home Assistant entities

Test 13 revision 13r2 removes six obsolete test entities:

- `terrarium_ha_test_uptime_seconds`; uptime remains in periodic Serial output,
- `terrarium_eeprom_save_config`; config changes already write immediately in
  this hardware test, while the final firmware uses delayed dirty-config writes
  without a Save button,
- `terrarium_rtc_time`; timekeeping remains visible through alarm behavior and
  Serial diagnostics,
- `terrarium_water_level_frequency`; the calibrated level and water status
  remain available,
- `terrarium_fan_min_pwm_percent`; the configured minimum remains represented
  by fan behavior and configuration controls,
- `terrarium_eeprom_boot_count`; EEPROM availability, validity, status, and
  write count remain available.

Their retained MQTT discovery entries are deleted when Test 13 connects. The 44
remaining Test 12 entities plus these seven IR entities give an explicit
ArduinoHA capacity of 51:

| Object ID | Type | Meaning |
|---|---|---|
| `terrarium_manual_ir_command` | Select | One of the 32 mapped remote commands |
| `terrarium_manual_ir_send` | Button | Queue the selected command |
| `terrarium_ir_queue_test` | Button | Queue the seven-command ordering test |
| `terrarium_ir_last_command` | Sensor | Last command actually transmitted |
| `terrarium_ir_send_status` | Sensor | Current queue/send result |
| `terrarium_ir_queue_depth` | Sensor | Commands currently waiting |
| `terrarium_ir_queue_overflow_count` | Sensor | Rejected full-queue attempts |

Possible IR status values:

| Status | Meaning |
|---|---|
| `READY` | Initial state after boot |
| `SELECTED` | HA selection changed; nothing sent |
| `QUEUED` | A command was appended |
| `TEST_SEQUENCE_QUEUED` | Complete seven-command test sequence appended |
| `SENT` | Last command transmitted |
| `QUEUE_FULL` | Command or complete test sequence rejected |
| `INVALID_SELECTION` | HA supplied an invalid select index |
| `INVALID_COMMAND` | Internal queue entry was outside the command table |
| `LAMP_ON_VERIFIED` / `LAMP_OFF_VERIFIED` | TCS confirmed the power-toggle direction |
| `LAMP_TOGGLE_VERIFY_FAILED` | An unknown-state toggle produced no clear direction |
| `LAMP_ON_VERIFY_FAILED` / `LAMP_OFF_VERIFY_FAILED` | A directed toggle did not produce the expected change |
| `LAMP_VERIFY_NO_TCS` | No TCS baseline was available when the command was sent |
| `LAMP_VERIFY_NO_TCS_DATA` | No settled TCS reading arrived before timeout |

Lamp verification results are published through `IR Send Status`. They no
longer overwrite `RTC Test Status`.

## Expected Serial output

Serial is optional and never gates boot. Typical lines are:

```text
AutoTerra hardware test 13: manual IR command queue
IR,selected=COLOR_WHITE
IR,status=QUEUED
IR,queued=COLOR_WHITE,depth=1
IR,protocol=NEC,address=0x4,command=0x58,name=COLOR_WHITE,repeats=0,queue_depth=0
STATUS,uptime_s=120,...,ir_queue_depth=0,ir_status=SENT
```

## Compile and OTA upload

Compile:

```powershell
$env:SKETCH = "sketches/system-tests/13_ha-light-runtime"
.\scripts\check-arduino.ps1
```

The binary is written below
`.build\sketches_system-tests_13_ha-light-runtime\13_ha-light-runtime.ino.bin`.

Locate `arduinoOTA.exe`:

```powershell
Get-ChildItem "$env:LOCALAPPDATA\Arduino15" -Recurse -Filter arduinoOTA.exe
Get-ChildItem $env:AUTOTERRA_ARDUINO_HOME -Recurse -Filter arduinoOTA.exe
```

Upload:

```powershell
& "<path-to-arduinoOTA.exe>" -address <ota-host-or-ip> -port 65280 -username arduino -password "<ota-password>" -sketch ".build\sketches_system-tests_13_ha-light-runtime\13_ha-light-runtime.ino.bin" -upload /sketch -b
```

## Validation checklist before Test 14

The original 13r1 behavior passed on hardware: boot without Serial, all 32
commands, channel boundaries, P1-P4 and factory presets, dynamic-program pause
and resume, FIFO ordering and overflow, MQTT republish without retransmission,
OTA during active light programs, and all retained Test 12 functions.

Revision 13r2 then passed its 51-entity cleanup and IR-only verification status
check. Revision 13r3 restores the already validated schedule semantics: a
manual toggle changes only Lamp Actual State; Lamp Expected State remains the
last schedule-driven expectation. Test 13 is complete.
