# Test 16: TCS34725 RGBW calibration data collection

Test 16 revision 16r11 is a cumulative build based on the accepted Test 15
sketch. It retains the complete water, TCS34725, SHT45, NTC, RTC/NTP, EEPROM,
fan, D11-safe compatibility, IR, fade, light-mode, schedule, WiFi/MQTT, watchdog, and
ArduinoOTA runtime. While calibration owns the lamp, competing light schedules,
fades, and manual IR transport are paused.

The goal is to collect commanded RGBW levels and dual-exposure TCS34725 RGBC
measurements under controlled and naturally changing ambient-light conditions.
The test does not implement an RGBW estimator.

## Wiring and safe startup

| Function | Nano 33 IoT pin | Test behavior |
|---|---|---|
| DS3231 I2C | A4 SDA / A5 SCL | NTP-synchronized RTC time |
| DS3231 INT/SQW | D2 | retained Test 15 alarm handling outside calibration |
| IR LED driver | D3 | IRremote NEC sender, LOW while idle |
| TCS34725 LED | D4 | output LOW, LED off |
| Fan PWM driver | D6 | effective 0% at boot through the inverting driver |
| DS3231 32 kHz | D8 | `INPUT_PULLUP`, no ISR |
| Fan tachometers | D9 / D10 | retained separate interrupts |
| Smart-switch button relay | D11 | Permanently LOW; pump actuation disabled in this calibration test |
| NTC | A0 | retained water-temperature measurement |
| Water level | A1 | retained frequency measurement and cutoff |
| TCS34725 INT | A7 | `INPUT_PULLUP`, falling-edge ISR |

D3, D4, D6, D8, and D11 enter their safe states before Serial setup. Serial
waits only for the configured short timeout. WiFi and OTA start first; I2C starts
as soon as the network stack has been stable for five seconds or after the
20-second rescue window, whichever makes progress possible. MQTT is therefore
not a prerequisite for I2C initialization.

The lamp uses the Test-13 NEC table with address `0x04` and repeats
`0`. All absolute P1-P4 and factory-preset commands used by
calibration are sent twice with at least 200 ms spacing. Relative +/- commands
are sent once.

## Credentials and HA device

Copy the validated local `Credentials.h` into this folder. It remains
ignored by Git. Without it, the sketch compiles against
`../../../Credentials.example.h` but cannot connect using placeholder
values.

The calibration publishes as its own HA device:

- unique ID: `autoterra_tcs_rgbw_calibration`
- name: `AutoTerra TCS RGBW Calibration`
- identity: `16_ha-tcs-rgbw-calibration.ino - 16r11`

On MQTT connection, revision 16r11 removes the retained discovery and state
topics for the former packed Sample Record, binary Room Light Request, and
Calibration RTC Time entities.

## Runtime robustness

The retained runtime uses the currently validated patterns:

1. WiFi and OTA are serviced before MQTT on every loop pass.
2. MQTT is reinitialized after 60 seconds of unsuccessful reconnects without
   restarting WiFi, OTA, RTC, or sensor state.
3. I2C startup and whole-bus recovery use up to nine SCL pulses followed by a
   STOP condition.
4. TCS STATUS and RGBC are read atomically in one 9-byte transaction.
5. `AINT` plus `AVALID` identifies a new sample. An
   `AVALID` sample reached through an already-cleared duplicate
   interrupt is discarded without being counted as an I2C failure.
6. Three consecutive TCS failures are required before availability drops.
7. RTC time and oscillator-stop state use checked register reads; lost power
   means invalid time, not missing hardware.
8. The approximately 32-second SAMD watchdog is disabled during OTA and stores
   a reset-safe loop-phase breadcrumb. After a watchdog reset, Calibration
   Status starts as `BOOT_WATCHDOG_<phase>`.

A calibration run still requires MQTT because every completed measurement must
reach HA. MQTT loss aborts and disarms the run. It does not resume or repeat IR
commands after reconnect.

## Lamp-state model

Power and RGBW levels are separate state dimensions:

- POWER OFF means the lamp was switched off with the POWER command.
- `R=0,G=0,B=0,W=0` while power is ON means the lamp is dark but
  still accepts +/- and preset commands.
- Reaching RGBW zero never sends POWER and never counts as an OFF baseline.
- Only `BASE`, phase completion, or a safe abort may use POWER to
  switch off.

Arming works from a physically ON or OFF lamp. It probes POWER using the signed
TCS Clear change, establishes WHITE by sending the preset twice, waits for a
fresh reading, then verifies physical OFF. Ambiguous power changes abort without
a second blind toggle.

Individual +/- steps are not optically accepted or rejected. Some real
single-step changes are too small for reliable TCS confirmation under ambient
light. Preset anchors bound any relative-command drift and make it visible in
the exported data.

## Home Assistant entities

The sketch exposes exactly 36 ArduinoHA entities:

| Object ID | Type | Purpose |
|---|---|---|
| `terrarium_calibration_rtc_status` | Sensor | RTC/NTP state |
| `terrarium_calibration_tcs_available` | Binary sensor | TCS and recent real A7 ISR heartbeat |
| `terrarium_calibration_arm` | Switch | RAM-only preparation and schedule enable |
| `terrarium_calibration_start_now` | Button | start one run immediately |
| `terrarium_calibration_active` | Binary sensor | run currently active |
| `terrarium_calibration_status` | Sensor | phase, completion, abort, or boot reason |
| `terrarium_calibration_room_light_request_state` | Sensor | IDLE, REQUEST_ON, or REQUEST_OFF |
| `terrarium_calibration_room_light_ack` | Switch | fresh acknowledgement of a one-shot request |
| `terrarium_light_lux` | Sensor | retained previous-test illuminance |
| `terrarium_calibration_live_raw_red` | Sensor | latest normal 154 ms red sample outside active acquisition |
| `terrarium_calibration_live_raw_green` | Sensor | latest normal 154 ms green sample outside active acquisition |
| `terrarium_calibration_live_raw_blue` | Sensor | latest normal 154 ms blue sample outside active acquisition |
| `terrarium_calibration_live_raw_clear` | Sensor | latest normal 154 ms Clear sample outside active acquisition |
| `terrarium_air_temperature` | Sensor | latest valid SHT45 temperature in degrees Celsius |
| `terrarium_air_humidity` | Sensor | latest valid unfiltered SHT45 relative humidity in percent |
| `terrarium_water_temperature_c` | Sensor | latest valid NTC water temperature in degrees Celsius |
| `terrarium_water_level` | Sensor | NO_LIQUID, LEVEL_1 through LEVEL_4, or UNKNOWN |
| `terrarium_calibration_sketch` | Sensor | filename and revision |
| `terrarium_calibration_phase` | Sensor | IDLE, ROOM_ON, or ROOM_OFF |
| `terrarium_calibration_target_kind` | Sensor | relative point, anchor, reset, preset, or baseline |
| `terrarium_calibration_target_power` | Binary sensor | commanded power dimension |
| `terrarium_calibration_target_red` | Sensor | commanded red level 0-10 |
| `terrarium_calibration_target_green` | Sensor | commanded green level 0-10 |
| `terrarium_calibration_target_blue` | Sensor | commanded blue level 0-10 |
| `terrarium_calibration_target_white` | Sensor | commanded white level 0-10 |
| `terrarium_calibration_short_raw_red` | Sensor | 24 ms red mean |
| `terrarium_calibration_short_raw_green` | Sensor | 24 ms green mean |
| `terrarium_calibration_short_raw_blue` | Sensor | 24 ms blue mean |
| `terrarium_calibration_short_raw_clear` | Sensor | 24 ms Clear mean |
| `terrarium_calibration_long_raw_red` | Sensor | 154 ms red mean |
| `terrarium_calibration_long_raw_green` | Sensor | 154 ms green mean |
| `terrarium_calibration_long_raw_blue` | Sensor | 154 ms blue mean |
| `terrarium_calibration_long_raw_clear` | Sensor | 154 ms Clear mean |
| `terrarium_calibration_short_saturated` | Binary sensor | short source sample reached its limit |
| `terrarium_calibration_long_saturated` | Binary sensor | long source sample reached its limit |
| `terrarium_calibration_measurement_sequence` | Sensor | monotonic commit marker published last |

The eight monitoring entities publish their latest valid values every 60 seconds
with force-update behavior and a 150-second expiry. SHT45, NTC, water-level, and
TCS acquisition keep their existing 30-second, 60-second, 2-second-window, and
interrupt-driven cycles; MQTT publication performs no extra measurement. A lost
water-level signal additionally publishes `UNKNOWN` immediately after the
current frequency window detects it. Relative humidity is intentionally not
clamped, so diagnostic values above 100 percent remain visible.

Live RGBC uses normal 154 ms / 1x samples. It remains active while Calibration
Arm is enabled but no arming or run state is active. It pauses throughout arming
and each active calibration sequence because those sequences own the TCS timing
and switch between 24 ms and 154 ms. The live entities then expire naturally.
After completion, abort, or TCS recovery, publication waits for a fresh normal
154 ms sample; no calibration exposure can leak into the live history.
For every completed measurement, phase, kind, power, target RGBW, both RGBC
means, and both saturation flags are published with force-update behavior.
`Calibration Measurement Sequence` is incremented and published last.
If any earlier publication fails, the sequence is not committed and the run
aborts.

RTC time remains an internal prerequisite for autonomous slots. It is not
published as a separate HA entity because HA timestamps plus Measurement
Sequence provide the acquisition timeline; RTC Status retains the useful clock
and synchronization diagnostics.

The sequence contains no timestamp and does not reset between runs during one
boot. In an HA export, use each sequence event as the sample boundary and take
the latest state at or immediately before that boundary from every other
calibration measurement entity. HA supplies the timestamps.

Export the actual room-light switch, outside illuminance, blind/roller-shutter
state, and optional weather for the same period. Join those histories by HA
timestamps. Calibration Phase is the requested experimental phase, not proof of
the room light's actual state.

## Measurement profile

Arming is non-persistent and is cleared by reboot, MQTT loss, OTA, disarm, or
any run abort. While armed, runs start at 00:00, 06:00, 12:00, and 18:00 RTC
time, at most once per slot and boot. Start Now runs the same sequence.

Each run requests a room-light ON phase and then an OFF phase. Every fresh ACK
releases the request back to `IDLE`; the firmware never maintains or
reasserts a room-light state during a phase.

Each acknowledged phase records exactly 200 committed measurements:

1. one physical lamp-OFF baseline,
2. R, G, B, and W separately through `1..10..9..0`,
3. exact comparisons after relative R10, B10, and W10 using RED, BLUE, and WHITE,
4. RG, RB, RW, GB, GW, and BW together through `1..10`,
5. an exact PURPLE comparison after relative RB10,
6. ALL through `1..10`,
7. each pair at `2/8`, `5/10`, and `8/2`,
8. a measured double-WHITE `RESET_WHITE` after each of the 17
   relative blocks,
9. P1-P4 plus RED, LIGHT_BLUE, PURPLE, WHITE, YELLOW, and BLUE.

There is no exact factory preset for pure green or the other unmatched pair
targets, so they are not mislabeled as confirmed anchors.

After the last relative IR command for a target, the runner waits 250 ms.
After the second transmission of an absolute preset, including every
`RESET_WHITE`, it waits 1500 ms. The longer preset delay is based on the first
complete 400-point hardware run: stable targets produced the expected
154/24 Clear ratio near 6.4, while direct preset transitions were still changing
during the short exposure after only 250 ms.

After settling, the TCS interrupt discards two complete integrations and
averages five at 24 ms, followed by the same two-plus-five process at 154 ms.
The interrupt keeps the loop non-blocking but does not replace settling or
integration time. A full two-phase run is expected to take roughly 14-20
minutes.

Each completed phase leaves the terrarium lamp physically OFF. If an abort
cannot determine the lamp state safely, it avoids a blind toggle, reports
UNKNOWN, and requires inspection before another arm attempt.

## Room-light one-shot control and restore

The Room Light Request is an event-like state, not a desired-state controller.
An HA automation may react only to transitions from `IDLE` to
`REQUEST_ON` or `REQUEST_OFF`. It must never mirror the
retained request continuously.

Create one persistent Input Select helper:

```yaml
input_select:
  autoterra_calibration_room_restore:
    name: AutoTerra calibration room restore
    options:
      - IDLE
      - RESTORE_ON
      - RESTORE_OFF
    initial: IDLE
```

The automation contract is:

1. On the first request of a run, store the real ceiling-light state before
   changing it.
2. Execute the requested action once, wait for the real state, then send ACK.
3. Do not correct later manual or normal-automation changes during a phase.
4. When Calibration Active becomes OFF or unavailable, restore the stored
   pre-run state once, synchronize ACK to the verified real state, and return
   the helper to IDLE.
5. On HA startup, retry a pending restore after entity state restoration.

The following template uses a ceiling light exposed as a switch and the entity
IDs observed with current Home Assistant MQTT naming. Replace
`switch.room_ceiling` and verify the generated calibration entity IDs in the
HA entity registry.

```yaml
alias: AutoTerra calibration room-light handshake
mode: queued
max: 20
triggers:
  - trigger: state
    entity_id: sensor.autoterra_tcs_rgbw_calibration_calibration_room_light_request
    from: IDLE
    to: REQUEST_ON
    id: request_on
  - trigger: state
    entity_id: sensor.autoterra_tcs_rgbw_calibration_calibration_room_light_request
    from: IDLE
    to: REQUEST_OFF
    id: request_off
  - trigger: state
    entity_id: binary_sensor.autoterra_tcs_rgbw_calibration_calibration_active
    id: lifecycle
  - trigger: state
    entity_id: switch.room_ceiling
    id: lifecycle
  - trigger: homeassistant
    event: start
    id: ha_start
actions:
  - if:
      - condition: trigger
        id: ha_start
    then:
      - delay: "00:00:10"
  - choose:
      - conditions:
          - condition: trigger
            id: [request_on, request_off]
          - condition: template
            value_template: >
              {{ states('switch.room_ceiling') in ['on', 'off'] }}
        sequence:
          - if:
              - condition: state
                entity_id: input_select.autoterra_calibration_room_restore
                state: IDLE
            then:
              - action: input_select.select_option
                target:
                  entity_id: input_select.autoterra_calibration_room_restore
                data:
                  option: >
                    {{ 'RESTORE_ON' if is_state('switch.room_ceiling', 'on')
                       else 'RESTORE_OFF' }}
          - choose:
              - conditions:
                  - condition: trigger
                    id: request_on
                sequence:
                  - action: switch.turn_on
                    target:
                      entity_id: switch.room_ceiling
                  - wait_template: "{{ is_state('switch.room_ceiling', 'on') }}"
                    timeout: "00:00:10"
                    continue_on_timeout: false
                  - action: switch.turn_on
                    target:
                      entity_id: switch.autoterra_tcs_rgbw_calibration_calibration_room_light_ack
              - conditions:
                  - condition: trigger
                    id: request_off
                sequence:
                  - action: switch.turn_off
                    target:
                      entity_id: switch.room_ceiling
                  - wait_template: "{{ is_state('switch.room_ceiling', 'off') }}"
                    timeout: "00:00:10"
                    continue_on_timeout: false
                  - action: switch.turn_off
                    target:
                      entity_id: switch.autoterra_tcs_rgbw_calibration_calibration_room_light_ack
      - conditions:
          - condition: trigger
            id: [lifecycle, ha_start]
          - condition: template
            value_template: >
              {{ not is_state('binary_sensor.autoterra_tcs_rgbw_calibration_calibration_active', 'on')
                 and not is_state(
                   'input_select.autoterra_calibration_room_restore', 'IDLE') }}
        sequence:
          - choose:
              - conditions:
                  - condition: state
                    entity_id: input_select.autoterra_calibration_room_restore
                    state: RESTORE_ON
                sequence:
                  - action: switch.turn_on
                    target:
                      entity_id: switch.room_ceiling
                  - wait_template: "{{ is_state('switch.room_ceiling', 'on') }}"
                    timeout: "00:00:10"
                    continue_on_timeout: false
              - conditions:
                  - condition: state
                    entity_id: input_select.autoterra_calibration_room_restore
                    state: RESTORE_OFF
                sequence:
                  - action: switch.turn_off
                    target:
                      entity_id: switch.room_ceiling
                  - wait_template: "{{ is_state('switch.room_ceiling', 'off') }}"
                    timeout: "00:00:10"
                    continue_on_timeout: false
          - if:
              - condition: state
                entity_id: switch.room_ceiling
                state: "on"
            then:
              - action: switch.turn_on
                target:
                  entity_id: switch.autoterra_tcs_rgbw_calibration_calibration_room_light_ack
            else:
              - action: switch.turn_off
                target:
                  entity_id: switch.autoterra_tcs_rgbw_calibration_calibration_room_light_ack
          - action: input_select.select_option
            target:
              entity_id: input_select.autoterra_calibration_room_restore
            data:
              option: IDLE
```

A manual room-light change during a run is allowed and is not corrected. It
changes the environmental classification of subsequent samples. At normal end
or abort, the selected policy restores the state that existed before the first
request.

## Important Calibration Status values

| Status | Meaning |
|---|---|
| `BOOT_*` | reset source reported by SAMD |
| `BOOT_WATCHDOG_<phase>` | watchdog reset and retained loop subsystem |
| `ARMING_*` / `ARMED` | power probe, double-WHITE anchor, verified OFF |
| `ARM_FAILED_RTC_ALARM_DISABLE` | checked RTC alarm disable failed |
| `ARM_REJECTED_TCS_INTERRUPT` | no recent real A7 edge; no IR sent |
| `WAITING_ROOM_ON_ACK` / `WAITING_ROOM_OFF_ACK` | one-shot request pending |
| `MEASURING_ROOM_ON` / `MEASURING_ROOM_OFF` | acknowledged requested phase |
| `ABORTED_MEASUREMENT_PUBLISH_FAILED` | no complete sequence commit reached HA |
| `ABORTED_TCS_*` | acquisition, configuration, or heartbeat failure |
| `ABORTED_MQTT_LOST` / `ABORTED_OTA` | safe interruption and disarm |
| `COMPLETE` | both requested phases processed |

## Compile

```powershell
$env:SKETCH = "sketches/system-tests/16_ha-tcs-rgbw-calibration"
.\scripts\check-arduino.ps1
```

## OTA upload on Windows

Locate the newest installed `arduinoOTA.exe` and upload the compiled
binary:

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

$DeviceIp = "192.168.1.123"
$OtaPassword = "your-ota-password"
$Binary = ".build\sketches_system-tests_16_ha-tcs-rgbw-calibration\16_ha-tcs-rgbw-calibration.ino.bin"

& $ArduinoOta -address $DeviceIp -port 65280 -username arduino -password $OtaPassword -sketch $Binary -upload /sketch -b
```

The installed OTA tool may report `Error flashing the sketch` after
its fixed timeout even when the board subsequently applies the image. Wait for
restart, then verify Sketch Identity, reset status, MQTT, and OTA reachability.

## Validation checklist

- [ ] Exactly 36 entities are discovered and the old Sample Record, RTC Time, and binary
      Room Light Request disappear.
- [ ] Sketch Identity reads `16_ha-tcs-rgbw-calibration.ino - 16r11`.
- [ ] Live RGBC and all four environmental values force-publish every 60 seconds
      with Arm OFF and while Arm is ON but idle.
- [ ] During arming and active runs, Live RGBC expires after 150 seconds while
      air, humidity, water temperature, and water level continue updating.
- [ ] After completion, abort, or TCS recovery, Live RGBC resumes only from a
      fresh 154 ms sample.
- [ ] SHT45, NTC, water-level, and TCS failure/recovery produce expiry or UNKNOWN
      as documented without creating a Measurement Sequence value.
- [ ] D3, D4, D6, D8, and D11 start safe before Serial.
- [ ] WiFi and OTA remain reachable without MQTT; I2C starts after at most 20 s.
- [ ] Retained Test-15 sensor, fan, EEPROM, pump-safety, and recovery behavior remains.
- [ ] A7 is required for arming; a cleared duplicate interrupt is not an I2C error.
- [ ] Arming from physical ON and OFF sends WHITE twice and ends verified OFF.
- [ ] Each acknowledged phase commits exactly 200 sequence values.
- [ ] R/G/B/W descend through level 0 while Target Power remains ON.
- [ ] RED, BLUE, WHITE, and PURPLE anchors follow matching relative targets.
- [ ] All 17 relative blocks end in measured double-WHITE `RESET_WHITE`.
- [ ] P1-P4 and all six factory presets are sent twice but recorded once each.
- [ ] Direct presets and RESET_WHITE settle for 1500 ms; relative targets retain
      the 250 ms delay.
- [ ] Every committed sequence has forced context, dual RGBC, and saturation rows.
- [ ] Requests return to IDLE after fresh ACK and are never reasserted.
- [ ] Manual room-light changes during a phase are not corrected.
- [ ] Original room-light ON and OFF both restore after completion or abort.
- [ ] Missing ACK skips only its phase after 60 seconds.
- [ ] MQTT reconnect repeats neither IR nor a measurement commit.
- [ ] OTA remains responsive during ACK waits, IR transitions, and integrations.
- [ ] Calibration and external histories join correctly by HA time.

The SAMD Wire implementation still has no portable transaction timeout. If a
peripheral holds a transaction indefinitely, the watchdog remains the final
recovery and resets the controller. Revision 16r11 reports the retained loop
phase in its initial Calibration Status so this reset can be localized.
