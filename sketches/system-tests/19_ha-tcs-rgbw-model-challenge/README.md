# Test 19: TCS RGBW model challenge
Revision 19r5 also keeps D11 permanently LOW; pump actuation remains outside
this focused model test.

Test 19 revision 19r5 validates a locally executable RGBW forward model against
lamp states that were not used to train it. It starts from Test 16r11 and keeps
its proven WiFi, MQTT, OTA, watchdog, I2C recovery, room-light handshake,
sensors, actuators, and dual-exposure acquisition.

The model is diagnostic only. It never sends corrective IR, changes a schedule,
or blocks a lamp command. The primary result is verification of the commanded
RGBW state; the independently searched RGBW estimate and confidence are
secondary diagnostics.

## Identity and capacity

- HA unique ID: `autoterra_tcs_rgbw_model_challenge`
- HA device name: `AutoTerra TCS RGBW Model Challenge`
- Sketch identity: `19_ha-tcs-rgbw-model-challenge.ino - 19r5`
- ArduinoHA entities: exactly 59, with explicit `HAMqtt` capacity 59
- Generated model: see the `RGBW Model Identity` entity and `model-data.h`

Use the existing local `Credentials.h` in this folder. It remains ignored and
must never be committed.

## Model source

The reproducible trainer lives in
`analysis/tcs-rgbw-model/train_model.py`. It consumes a long-form Home Assistant
history export and joins target/RGBC state at each Measurement Sequence commit.
Sequence values are boot-local, so the trainer also separates firmware boots,
runs, and ROOM_ON/ROOM_OFF phases.

For each phase, the 154 ms OFF baseline is subtracted from R, G, B, and Clear.
A quadratic forward model maps commanded RGBW levels 0-10 to this corrected
RGBC vector. Leave-one-run-out errors define channel scales and the
MATCH/MISMATCH thresholds. The generated header records the coefficient set,
training fingerprint, sample count, run count, thresholds, and baseline range.
Raw CSV exports are not part of the repository.

The 24 ms exposure remains a saturation and acquisition-quality check. Test 19
uses the long 154 ms exposure for the model and marks Clear or any other long
channel at or above 62258 counts as `SATURATED`.

## Challenge sequence

A run contains two room-light phases and exactly 160 committed challenge
samples. The first phase alternates deterministically for each six-hour RTC
slot, so successive scheduled runs alternate between ROOM_ON-first and
ROOM_OFF-first. Each phase:

1. Requests and freshly acknowledges its room-light state.
2. Captures an uncommitted dual-exposure physical-OFF baseline.
3. Evaluates all 80 holdout targets in a deterministic slot- and phase-dependent
   permutation.
4. Captures another uncommitted physical-OFF baseline after every eight
   committed targets.
5. Switches the terrarium lamp physically OFF before the next phase or cleanup.

Each phase contains:

- 16 repeated controls: WHITE, RED, BLUE, PURPLE, and P1-P4 twice each;
- 16 weak mixed targets intended to expose low-signal ambiguity;
- 48 deterministic space-filling mixed RGBW targets.

The complete holdout list is reviewable in `challenge-profile.ino`. Every
permutation still contains each target exactly once per phase. These 80 states
must not be added to the training set before Test 19 is accepted.

A real change of the room-light, window, or roller context during target work
discards the in-flight measurement, turns only the terrarium lamp OFF, captures
a new baseline, and retries the same target. It never changes the ceiling light.
Outside lux is continuous metadata and does not itself restart acquisition.
Repeated commands with the same discrete state only refresh their timestamps.

Before every challenge target, WHITE is sent twice. The target is then reached
through relative +/- commands or a direct preset sent twice. IR commands retain
the validated minimum 200 ms spacing. Static relative targets settle for 250 ms
and presets for 1500 ms before dual-exposure acquisition.

A deterministic wrong RGBW candidate is scored for every sample but is never
sent to the lamp. Its purpose is to detect false MATCH results.

## Runtime inference

The expected target is evaluated immediately against its predicted corrected
RGBC vector. Verification states are:

| Status | Meaning |
|---|---|
| `MATCH` | expected-state residual is within the run-wise match threshold |
| `MISMATCH` | expected-state residual exceeds the mismatch threshold |
| `INCONCLUSIVE_AMBIGUOUS` | residual lies between both thresholds |
| `INCONCLUSIVE_LOW_SIGNAL` | expected optical signal is below the trained floor |
| `INCONCLUSIVE_BASELINE` | no current phase baseline is available |
| `INCONCLUSIVE_BASELINE_RANGE` | the current physical-OFF baseline lies outside the range represented by the training data |
| `SATURATED` | at least one long-exposure channel reached the 95% exclusion limit |
| `TCS_UNAVAILABLE` | no valid TCS evaluation is possible |
| `UNSUPPORTED` | reserved for states the model cannot represent |

The diagnostic estimate searches all 11^4 = 14641 RGBW states. Candidate
ranking compares squared residuals and calculates square roots only for the
winning pair, which is mathematically equivalent to the previous ranking but
substantially cheaper on the Cortex-M0+. Search work is limited to at most
50 ms per loop pass, comfortably inside the original two-second OTA/MQTT
service requirement. Candidate margin and fit residual produce a 0-100%
confidence value.

Power OFF and powered-on RGBW `0,0,0,0` remain distinct. The challenge does not
claim a channel estimate when acquisition is unavailable, saturated, or lacks a
phase baseline.

## Optional HA context

Four writable entities let Home Assistant report external conditions:

| Entity | Meaning |
|---|---|
| `Model Context Room Light` | actual ceiling-light state |
| `Model Context Outside Lux` | current outside illuminance |
| `Model Context Window Open` | actual window contact state |
| `Model Context Roller Closed` | actual roller/blind state |

They are RAM-only and become stale after 10 minutes. Home Assistant may refresh
them on source-state changes and every five minutes. The sketch never controls
the source devices through these entities. Manual room-light changes remain
allowed and are merely visible as context.

Context affects confidence and domain-coverage status only. MATCH/MISMATCH,
forward prediction, candidate ranking, IR operation, and completion all work
without Home Assistant context.

## Home Assistant room-light handshake

ACK remains separate from `Model Context Room Light`: the context reports the
actual ambient condition, while ACK is a fresh response to the current request.
The lifecycle cleanup restores the original ceiling-light state, waits for the
verified real state, synchronizes ACK to that state, and only then clears the
restore helper. Replace `switch.room_ceiling` with the real entity. The separate
automation that mirrors the real light into `Model Context Room Light` remains
active.

```yaml
alias: AutoTerra calibration room-light handshake
triggers:
  - trigger: state
    entity_id:
      - sensor.autoterra_tcs_rgbw_model_challenge_calibration_room_light_request
    from:
      - IDLE
    to:
      - REQUEST_ON
      - REQUEST_OFF
    id: request
  - trigger: state
    entity_id:
      - binary_sensor.autoterra_tcs_rgbw_model_challenge_calibration_active
      - switch.room_ceiling
    id: lifecycle
  - trigger: homeassistant
    event: start
    id: ha_start
conditions: []
actions:
  - if:
      - condition: trigger
        id: ha_start
    then:
      - delay: '00:00:10'
  - choose:
      - conditions:
          - condition: trigger
            id: request
          - condition: state
            entity_id: >-
              binary_sensor.autoterra_tcs_rgbw_model_challenge_calibration_active
            state:
              - 'on'
          - condition: template
            value_template: >
              {{ states('switch.room_ceiling') in ['on', 'off']
              }}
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
                  option: |
                    {{ 'RESTORE_ON'
                       if is_state('switch.room_ceiling', 'on')
                       else 'RESTORE_OFF' }}
          - choose:
              - conditions:
                  - condition: state
                    entity_id: >-
                      sensor.autoterra_tcs_rgbw_model_challenge_calibration_room_light_request
                    state:
                      - REQUEST_ON
                sequence:
                  - action: switch.turn_on
                    target:
                      entity_id: switch.room_ceiling
                  - wait_template: |
                      {{ is_state('switch.room_ceiling', 'on') }}
                    timeout: '00:00:10'
                    continue_on_timeout: false
                  - action: switch.turn_on
                    target:
                      entity_id: >-
                        switch.autoterra_tcs_rgbw_model_challenge_calibration_room_light_ack
                    data: {}
              - conditions:
                  - condition: state
                    entity_id: >-
                      sensor.autoterra_tcs_rgbw_model_challenge_calibration_room_light_request
                    state:
                      - REQUEST_OFF
                sequence:
                  - action: switch.turn_off
                    target:
                      entity_id: switch.room_ceiling
                  - wait_template: >
                      {{ is_state('switch.room_ceiling', 'off')
                      }}
                    timeout: '00:00:10'
                    continue_on_timeout: false
                  - action: switch.turn_off
                    target:
                      entity_id: >-
                        switch.autoterra_tcs_rgbw_model_challenge_calibration_room_light_ack
                    data: {}
      - conditions:
          - condition: trigger
            id:
              - lifecycle
              - ha_start
          - condition: template
            value_template: |
              {{ not is_state(
                   'binary_sensor.autoterra_tcs_rgbw_model_challenge_calibration_active',
                   'on')
                 and not is_state(
                   'input_select.autoterra_calibration_room_restore',
                   'IDLE') }}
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
                    data: {}
                  - wait_template: |
                      {{ is_state('switch.room_ceiling', 'on') }}
                    timeout: '00:00:10'
                    continue_on_timeout: false
              - conditions:
                  - condition: state
                    entity_id: input_select.autoterra_calibration_room_restore
                    state: RESTORE_OFF
                sequence:
                  - action: switch.turn_off
                    target:
                      entity_id: switch.room_ceiling
                    data: {}
                  - wait_template: >
                      {{ is_state('switch.room_ceiling', 'off')
                      }}
                    timeout: '00:00:10'
                    continue_on_timeout: false
          - if:
              - condition: state
                entity_id: switch.room_ceiling
                state: "on"
            then:
              - action: switch.turn_on
                target:
                  entity_id: >-
                    switch.autoterra_tcs_rgbw_model_challenge_calibration_room_light_ack
            else:
              - action: switch.turn_off
                target:
                  entity_id: >-
                    switch.autoterra_tcs_rgbw_model_challenge_calibration_room_light_ack
          - action: input_select.select_option
            target:
              entity_id: input_select.autoterra_calibration_room_restore
            data:
              option: IDLE
mode: queued
max: 20
```

## Added model entities

Test 19 retains the 36 Test-16 calibration/monitoring entities and adds exactly
23 model entities:

| Added entity | Purpose |
|---|---|
| four `Model Context ...` inputs | optional room/outside/window/roller context |
| `RGBW Model Identity` | generated coefficient-set identity |
| `RGBW Estimated Power` | ON or UNKNOWN from corrected signal strength |
| four `RGBW Estimated ...` sensors | best local R/G/B/W candidate 0-10 |
| `RGBW Verification` | expected-state result |
| `RGBW Estimate Confidence` | diagnostic confidence percent |
| `RGBW Expected Residual` | normalized residual for commanded target |
| `RGBW Candidate Margin` | separation between best and second candidate |
| `RGBW Baseline Status` | missing, phase mismatch, trained range, or out of range |
| `RGBW Baseline Age` | seconds since current phase baseline |
| `RGBW Context Status` | FULL_FRESH, PARTIAL_FRESH, STALE, or NOT_PROVIDED |
| `RGBW Evaluated Count` | committed model evaluations this boot |
| `RGBW Exact Count` | exact four-channel estimate count |
| `RGBW Within One Count` | all four estimates within one step |
| `RGBW Mismatch Count` | expected target classified MISMATCH |
| `RGBW Inconclusive Count` | all inconclusive/unsupported evaluations |
| `RGBW Negative False Match Count` | wrong candidates incorrectly classified MATCH |

## Text and availability state reference

Home Assistant's states `unknown` and `unavailable` are not firmware status
texts. `unknown` normally means that the entity has been discovered but this
boot has not published a value yet. `unavailable` means either that the shared
MQTT device availability is offline or that the entity's own `expire_after`
timer elapsed. A literal firmware value such as `STALE`, `MISSING`, or
`TCS_UNAVAILABLE` remains an available MQTT state and has the meaning documented
below.

### RGBW model status sensors

| Entity | Value | Exact meaning | Effect on the run |
|---|---|---|---|
| `RGBW Context Status` | `FULL_FRESH` | All four optional context inputs (room light, outside lux, window, and roller) have been received within the last 10 minutes. | Confidence factor 1.00; never gates acquisition. |
| `RGBW Context Status` | `PARTIAL_FRESH` | At least one, but not all four, context inputs is fresh. Missing or older inputs are not substituted. | Confidence factor 0.95; the run continues. |
| `RGBW Context Status` | `STALE` | At least one context input has been provided since boot, but none has been refreshed within 10 minutes. This says nothing about TCS freshness. | Confidence factor 0.90; the run continues without delay or abort. |
| `RGBW Context Status` | `NOT_PROVIDED` | No context input has been received since boot. | Confidence factor 0.90; the run continues. |
| `RGBW Baseline Status` | `FRESH` | The physical-OFF baseline exists for the current `ROOM_ON` or `ROOM_OFF` phase and its Clear value lies inside the trained baseline range. | Normal model evaluation. |
| `RGBW Baseline Status` | `MISSING` | No phase baseline is currently valid, for example before capture or after completion/abort invalidated it. | The next evaluation is `INCONCLUSIVE_BASELINE`; normal phase startup captures a baseline first. |
| `RGBW Baseline Status` | `PHASE_MISMATCH` | A baseline exists, but it belongs to the other room-light phase. | The evaluation is `INCONCLUSIVE_BASELINE`; no cross-phase baseline is used. |
| `RGBW Baseline Status` | `OUTSIDE_TRAINING_RANGE` | A same-phase baseline exists, but its Clear value is outside the minimum/maximum represented by the training data. | The sample is committed as `INCONCLUSIVE_BASELINE_RANGE`; MATCH/MISMATCH classification and exhaustive estimation are skipped. |
| `RGBW Estimated Power` | `ON` | Baseline-corrected RGBC signal is above the model's minimum expected optical norm. | Diagnostic only. |
| `RGBW Estimated Power` | `UNKNOWN` | The corrected signal is too weak to prove ON, or no committed estimate exists yet. The model deliberately does not infer `OFF` from a weak optical signal. | Diagnostic only. |
| `RGBW Verification` | `MATCH` | Residual of the commanded RGBW target is at or below the learned match threshold. | Counts as a successful expected-state match. |
| `RGBW Verification` | `MISMATCH` | Residual of the commanded RGBW target is at or above the mismatch threshold. | Counts as mismatch, but does not interrupt the challenge. |
| `RGBW Verification` | `INCONCLUSIVE_AMBIGUOUS` | Residual lies between match and mismatch thresholds. | Counts as inconclusive; the run continues. |
| `RGBW Verification` | `INCONCLUSIVE_LOW_SIGNAL` | The model predicts too little optical signal for this target to classify it reliably. | Counts as inconclusive; the run continues. |
| `RGBW Verification` | `INCONCLUSIVE_BASELINE` | No valid baseline for the current room-light phase was available to this evaluation. | Counts as inconclusive; the run continues. |
| `RGBW Verification` | `INCONCLUSIVE_BASELINE_RANGE` | The phase baseline lies outside the model's trained Clear range. | Counts as inconclusive; no estimate is accepted, the run continues, and later checkpoints may restore a valid baseline. |
| `RGBW Verification` | `SATURATED` | At least one 154 ms RGBC channel reached 62258 counts or more. | Sample is committed as inconclusive and must not be used as a normal model result. |
| `RGBW Verification` | `TCS_UNAVAILABLE` | The model was invoked without an available TCS. | Diagnostic result; the acquisition state machine normally also aborts on confirmed TCS loss. |
| `RGBW Verification` | `UNSUPPORTED` | Reserved for a target outside the model's representable domain. Current Test-19 challenge targets do not emit it. | Counts as inconclusive. |

`RGBW Context Status = STALE` is therefore expected when the existing HA
automation only writes a context after a real change. This is intentional:
freshness never blocks or invalidates a measurement and the automation need not
send keepalive updates. Retain the status in the export and decide during
analysis whether to include or stratify that sample.

### Calibration control and progress sensors

| Entity | Value | Meaning |
|---|---|---|
| `Calibration Room Light Request` | `IDLE` | No fresh room-light acknowledgement is requested. The automation may restore normal room-light operation. |
| `Calibration Room Light Request` | `REQUEST_ON` | Set the room light ON and then send a fresh ON command to `Calibration Room Light ACK`. |
| `Calibration Room Light Request` | `REQUEST_OFF` | Set the room light OFF and then send a fresh OFF command to `Calibration Room Light ACK`. |
| `Calibration Phase` | `IDLE` | No ROOM_ON/ROOM_OFF measurement phase is currently committing samples. |
| `Calibration Phase` | `ROOM_ON` | Samples belong to the requested and acknowledged room-light-ON phase. |
| `Calibration Phase` | `ROOM_OFF` | Samples belong to the requested and acknowledged room-light-OFF phase. |
| `Calibration Target Kind` | `CTRL_<name>_A` or `CTRL_<name>_B` | First or second repetition of WHITE, RED, BLUE, PURPLE, or P1-P4 control target. |
| `Calibration Target Kind` | `WEAK_01` through `WEAK_16` | Deliberately weak mixed RGBW target for low-signal/ambiguity testing. |
| `Calibration Target Kind` | `SPACE_01` through `SPACE_48` | Deterministic space-filling holdout target. Exact RGBW values are in `challenge-profile.ino`. |
| `Water Level` | `NO_LIQUID` | Valid sensor frequency classified as the no-liquid reference. |
| `Water Level` | `LEVEL_1` through `LEVEL_4` | Valid sensor frequency classified as the corresponding physical water level. |
| `Water Level` | `UNKNOWN` | No usable interrupt/frequency window, signal below the minimum, or no classification within tolerance. This value is published immediately on signal loss. |
| `Sketch Identity` | `19_ha-tcs-rgbw-model-challenge.ino - 19r5` | Exact uploaded sketch and revision, published on each MQTT connection. |
| `RGBW Model Identity` | generated model version string | Exact coefficient set compiled into `model-data.h`; use it to separate exports made with different models. |

`Calibration Target Kind`, target RGBW, both exposure records, model result, and
the diagnostic counters belong to one record only when `Calibration Measurement
Sequence` changes. Values visible before that final commit may be a retry of the
same record and must not be counted separately.

### Calibration Status

`Calibration Status` is the state-machine diagnosis. The following table covers
every value emitted by revision 19r5; wildcard rows enumerate the finite suffixes
explicitly.

| Value | Meaning | Run consequence |
|---|---|---|
| `BOOT_POWER_ON`, `BOOT_SYSTEM_RESET`, `BOOT_EXTERNAL_RESET`, `BOOT_BROWNOUT_RESET`, or `BOOT_RESET` | SAMD reset cause captured at startup. | Initial information only. |
| `BOOT_WATCHDOG_<phase>` | Watchdog reset; `<phase>` is `IDLE`, `SETUP`, `WIFI`, `OTA`, `MQTT`, `I2C`, `SENSORS`, `RTC`, `CALIBRATION`, `PUBLISH`, `UNKNOWN`, or `INVALID_BREADCRUMB`. | Previous run ended at reset; a new run is not resumed automatically. |
| `DISARMED` | User switched Calibration Arm off. The lamp is forced OFF when its state is known, ownership is released, and the baseline is invalidated. | Current arming/run ends. |
| `ARM_REJECTED_PREREQUISITE` | At least one prerequisite is missing: MQTT, RTC, NTP sync, TCS availability/interrupt, or a fresh normal TCS sample. | No IR command is sent; not armed. |
| `ARM_REJECTED_TCS_INTERRUPT` | A7 has no recently proven hardware interrupt activity. | No IR command is sent; not armed. |
| `ARM_FAILED_RTC_ALARM_DISABLE` | The checked DS3231 alarm-disable operation failed before calibration took ownership of the lamp. | Arming aborts. |
| `ARMING_POWER_PROBE` | Arming starts from a fresh Clear baseline and is about to send the probe POWER toggle. | Transitional. |
| `ARMING_VERIFY_PROBE` | Probe toggle was sent; waiting for a fresh settled Clear delta. | Transitional. |
| `ARMING_PROBE_FOUND_ON` | Positive probe delta proved that the toggle switched the lamp ON. | Continues to WHITE anchoring. |
| `ARMING_PROBE_FOUND_OFF` | Negative probe delta proved that the toggle switched the lamp OFF. | Sends another POWER to establish ON. |
| `ARMING_VERIFY_ON` | POWER-to-ON was sent after an OFF probe result; waiting for a positive Clear delta. | Transitional. |
| `ARMING_ON_VERIFIED` | The explicit ON transition was confirmed. | Continues to WHITE anchoring. |
| `ARMING_WAIT_WHITE_SAMPLE` | WHITE was sent twice; waiting for a fresh settled TCS sample. | Transitional. |
| `ARMING_WHITE_ANCHORED` | WHITE sample established the internal RGBW state `{0,0,0,10}`. | Continues to verified OFF. |
| `ARMING_VERIFY_OFF` | Final arming POWER toggle was sent; waiting for a negative Clear delta. | Transitional. |
| `ARMED` | Lamp OFF is verified, its RGBW anchor is known, schedules are disabled, and autonomous challenge slots may start. | Ready; not currently running. |
| `ARMED_TCS_RECOVERING` | While armed but idle, confirmed TCS staleness made the sensor unavailable and recovery is being attempted. | Remains armed; no run starts until recovered. |
| `ARMED_TCS_RECOVERED` | Idle armed TCS recovery succeeded and interrupt sampling resumed. | Ready again after a fresh sample. |
| `ARM_FAILED_POWER_PROBE` | Probe produced no unambiguous positive/negative Clear transition before timeout. | Arming aborts. |
| `ARM_FAILED_ON_VERIFY` | The explicit ON operation produced a negative or timed-out Clear response. | Arming aborts. |
| `ARM_FAILED_WHITE_SAMPLE` | No fresh settled sample arrived after the double-WHITE anchor. | Arming aborts. |
| `ARM_FAILED_OFF_VERIFY` | The final OFF operation produced a positive or timed-out Clear response. | Arming aborts. |
| `START_REJECTED_NOT_ARMED` | Start button was pressed without successful arming; autonomous slots are ignored while unarmed. | No run starts. |
| `START_REJECTED_BUSY` | Start button was pressed while arming or a run was already active. | Existing work continues; no second run starts. |
| `START_REJECTED_PREREQUISITE` | At start time the known lamp state, MQTT, RTC/NTP, TCS, or TCS interrupt prerequisite is no longer valid. | No run starts; arm state is retained. |
| `START_REJECTED_TCS_INTERRUPT` | A7 interrupt health is not currently proven at start time. | No run starts; arm state is retained. |
| `WAITING_ROOM_ON_ACK` | `REQUEST_ON` was published; waiting up to 60 seconds for a fresh matching ACK command. | Acquisition waits. |
| `WAITING_ROOM_OFF_ACK` | `REQUEST_OFF` was published; waiting up to 60 seconds for a fresh matching ACK command. | Acquisition waits. |
| `PHASE_SKIPPED_RELEASING_REQUEST` | The first requested phase received no fresh matching ACK in 60 seconds. Its request is released before the other phase is requested. | Run continues with the second phase, independent of whether ON or OFF came first. |
| `COMPLETE_PHASE_SKIPPED` | The second requested phase received no fresh matching ACK in 60 seconds. | Run ends successfully but without that phase. |
| `CAPTURING_BASELINE_ROOM_ON` or `CAPTURING_BASELINE_ROOM_OFF` | Capturing the initial uncommitted physical-OFF dual-exposure baseline for the named phase. | Acquisition active. |
| `REBASELINE_CHECKPOINT` | Eight more targets were committed and a new uncommitted physical-OFF baseline is being captured. | The next target waits; Sequence does not advance. |
| `REBASELINE_CONTEXT_CHANGE` | Room-light, window, or roller state changed during target work. The in-flight record was discarded and a new physical-OFF baseline is being captured. | The same target is retried; no partial Sequence is committed. |
| `CHALLENGE_ROOM_ON` or `CHALLENGE_ROOM_OFF` | Applying, settling, measuring, evaluating, and committing the 80 permuted challenge targets for the named phase. | Acquisition active. |
| `MEASUREMENT_PUBLISH_RETRY` | At least one field or the final Sequence publish failed while MQTT still reports connected. The complete record is frozen and retried every 500 ms. | IR and target progression pause; no duplicate Sequence is created. |
| `ABORTED_MEASUREMENT_PUBLISH_TIMEOUT` | The frozen record could not be completely committed within 10 seconds. | Run aborts and disarms. |
| `ABORTED_MQTT_LOST` | MQTT disconnected while calibration owned the lamp. | Run/arming aborts and disarms. |
| `ABORTED_OTA` | OTA started while calibration owned the lamp. | Run/arming aborts and disarms before OTA. |
| `ABORTED_TCS_CONFIG_FAILED` | Changing TCS integration time or clearing its interrupt failed. | Run/arming aborts and disarms. |
| `ABORTED_TCS_TIMEOUT` | A dual-exposure acquisition did not complete before its timeout. | Run aborts and disarms. |
| `ABORTED_TCS_READ_FAILED` | Confirmed TCS sample/register read failure made the sensor unavailable. | Run/arming aborts and disarms. |
| `ABORTED_TCS_UNAVAILABLE` | TCS or its interrupt was already unavailable while calibration owned the lamp. | Run/arming aborts and disarms. |
| `ABORTED_TCS_STALE` | Repeated stale sampling was confirmed during calibration ownership. | Run/arming aborts and disarms. |
| `ABORTED_TCS_INTERRUPT_STALE` | The hardware-interrupt health window failed while calibration owned the lamp. | Run/arming aborts and disarms. |
| `COMPLETE` | Both requested phases reached their normal end, including any phase explicitly skipped after ACK timeout. | Run ends, lamp is forced OFF, calibration stays armed, and normal TCS mode is restored. |

### Calibration RTC Status

This sensor reports the inherited DS3231/NTP subsystem, not the progress of the
RGBW challenge. RTC failures prevent new arming/start operations, but a context
status or expired Lux value never changes this sensor.

| Value | Meaning |
|---|---|
| `STARTING` | RTC subsystem has not completed its first initialization attempt. |
| `I2C_INITIALIZING` | The shared I2C subsystem is being initialized. |
| `I2C_BUS_RECOVERING` | All I2C devices were unavailable long enough to trigger SCL-pulse/STOP bus recovery and reinitialization. |
| `I2C_BUS_STUCK` | Bus release/restart failed. |
| `RTC_NOT_FOUND` | DS3231 did not acknowledge or `rtc.begin()` failed. |
| `RTC_STATUS_READ_FAILED` | The DS3231 oscillator-stop/lost-power status register could not be read. |
| `RTC_READ_FAILED` | A checked RTC date/time read failed. |
| `RTC_READ_FAILED_CONFIRMED` | Three consecutive calibration RTC cache reads failed. |
| `RTC_SYNC_VERIFY_FAILED` | NTP time was written, but the checked RTC readback failed. |
| `RTC_ALARM_READ_FAILED` | RTC interrupt occurred, but the alarm status register could not be read. |
| `RTC_ALARM_DISABLE_FAILED` | Calibration could not disable and clear both inherited schedule alarms. |
| `RTC_INTERRUPT_UNAVAILABLE` | D2 is not exposed as a valid external interrupt by the compiled board variant. |
| `RTC_INTERRUPT_STUCK_LOW` | D2 remained LOW after alarm flags were cleared, or the RTC interrupt could not be attached safely. |
| `RTC_TIME_INVALID` | DS3231 reports oscillator stop/lost power; no alarm is trusted until NTP sets time. |
| `WAITING_FOR_NTP` | RTC is present but no accepted NTP synchronization is available yet. |
| `WAITING_FOR_ALARMS_NTP_PENDING` | Stored RTC time is valid and standalone alarms are armed, while the daily NTP refresh is still pending. |
| `NTP_REQUEST_SENT` | UDP NTP request was sent and a response is pending. |
| `NTP_REQUEST_FAILED` | NTP request could not be sent. |
| `NTP_TIMEOUT` | No valid NTP response arrived before timeout. |
| `TIME_SYNCED` | NTP was accepted and written to RTC; no standalone schedule alarms are required in the current light mode. |
| `WAITING_FOR_ALARMS` | NTP was accepted and both standalone alarms are armed. |
| `ALARM_CONFIG_INVALID` | Standalone day and night times are identical, so alarms are not armed. |
| `ALARM_SETUP_FAILED` | RTC time was synchronized, but alarm programming or interrupt setup failed. |
| `ALARM_REARM_FAILED` | At least one alarm fired, but programming the next daily pair failed. |
| `STANDALONE_DAY_ALARM` | Alarm 1 fired and the day schedule request was accepted. |
| `STANDALONE_NIGHT_ALARM` | Alarm 2 fired and the night schedule request was accepted. |
| `STANDALONE_AMBIGUOUS_ALARMS` | Both DS3231 alarm flags were set in the same interrupt handling pass. |
| `SCHEDULE_REJECTED` | A single RTC alarm fired, but its light schedule target was rejected by schedule prerequisites. |

### Numeric availability during a run

`Light Illuminance` is the inherited, best-effort 154 ms TCS Lux monitor. It has
a 30-second `expire_after`. During target changes and dual-exposure ownership,
the calibration state machine may spend more than 30 seconds without publishing
a normal fresh Lux value, so HA can show this entity as `unavailable` one or more
times while Short/Long RGBC acquisition and the challenge continue normally.
The model consumes the committed 154 ms raw RGBC record, not this Lux entity.

Therefore, an unavailable `Light Illuminance` alone is not evidence of a TCS or
run failure. Use these signals instead:

| Signal | Interpretation |
|---|---|
| `Calibration TCS Available = on` and advancing `Calibration Measurement Sequence` | Required TCS acquisition and record commits are healthy, even if Lux is unavailable. |
| `Calibration TCS Available = off` | TCS/A7 interrupt health is not currently proven; arming/start is rejected and confirmed loss during ownership aborts. |
| `Calibration Live Raw ... = unavailable` during a run | Expected: four live RGBC entities intentionally pause and expire after 150 seconds while dual-exposure entities own the TCS. |
| Air temperature, humidity, water temperature, or live RGBC `unavailable` outside their intentional pause | Their 150-second freshness timer elapsed without another valid value; no fabricated replacement is sent. |
| `Water Level = UNKNOWN` | Immediate water-frequency signal/classification failure, distinct from MQTT availability. |

For every accepted target, model fields and all existing target/RGBC fields are
published first. `Calibration Measurement Sequence` is published last and is
the only complete-record commit marker. MQTT reconnect republishes state but
never sends IR or creates another sequence.
A failed field or Sequence publication keeps the current measurement frozen and
sets `MEASUREMENT_PUBLISH_RETRY`. The complete record is retried every 500 ms;
IR and target progression remain stopped. Counters are only committed after the
Sequence succeeds. A continuously failing connected session aborts after 10
seconds with `ABORTED_MEASUREMENT_PUBLISH_TIMEOUT`; an actual disconnect remains
`ABORTED_MQTT_LOST`.

## Compile

```powershell
$env:SKETCH = "sketches/system-tests/19_ha-tcs-rgbw-model-challenge"
.\scripts\check-arduino.ps1
```

The Nano 33 IoT `InternalStorage` OTA backend divides the application flash in
half. Despite the normal compile output naming 262144 bytes as the maximum, an
OTA image must stay at or below approximately 126976 bytes. Revision 19r5
therefore compiles out the inherited verbose Test-16 diagnostics while retaining
one compact `BOOT` line and one `SAMPLE` line per committed measurement on
Serial. Keep `VERBOSE_SERIAL_DIAGNOSTICS` disabled for OTA builds and verify the
reported sketch size before upload.

The pinned 19r5 build reports 126044 bytes and produces a 126060-byte
binary, leaving 916 bytes of OTA staging reserve.

## OTA upload on Windows

After compiling, locate the newest installed `arduinoOTA.exe` and upload the
matching binary:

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
$Binary = ".build\sketches_system-tests_19_ha-tcs-rgbw-model-challenge\19_ha-tcs-rgbw-model-challenge.ino.bin"

& $ArduinoOta -address $DeviceIp -port 65280 -username arduino -password $OtaPassword -sketch $Binary -upload /sketch -b
```

`Internal Server Error` means that the board rejected the upload before applying
it, most commonly because the binary exceeds the `InternalStorage` OTA limit.
This differs from the tool's later fixed-timeout message.

The installed OTA tool may report `Error flashing the sketch` after its fixed
timeout even if the board applies the image. Wait for restart, then verify
Sketch Identity, reset status, MQTT, and renewed OTA reachability.

## Acceptance checklist

- [ ] Exactly 59 entities appear under the separate Test-19 device.
- [ ] Sketch and model identities match this README and `model-data.h`.
- [ ] ROOM_ON and ROOM_OFF each commit exactly 80 contiguous Sequence values.
- [ ] Successive six-hour slots alternate which room phase runs first.
- [ ] Every target begins from a measured double-WHITE anchor.
- [ ] Initial and eight-target checkpoint OFF baselines do not advance Sequence.
- [ ] A discrete context change discards the in-flight record, rebaselines, and retries the same target.
- [ ] All 16 control, 16 weak, and 48 space-filling targets occur exactly once per phase despite permutation.
- [ ] Model fields arrive before the corresponding Sequence commit.
- [ ] A transient publish failure retries the same sample without IR or Sequence changes.
- [ ] Model counters advance only after a successful Sequence commit.
- [ ] Restore cleanup synchronizes ACK to the verified real ceiling-light state.
- [ ] Correct supported targets reach at least 95% MATCH.
- [ ] Negative False Match Count remains zero.
- [ ] At least 70% of samples have confidence greater than or equal to 70%.
- [ ] At least 90% of those confidence >=70% estimates place all four channels within +/-1.
- [ ] Weak red/mixed states may become inconclusive but never false confident MATCH.
- [ ] Samples at or above 62258 long counts report SATURATED.
- [ ] Context can be absent or stale without blocking a run.
- [ ] Context staleness remains nonblocking; discrete changes only rebaseline the terrarium lamp and never operate the ceiling light.
- [ ] Candidate search does not stall OTA, MQTT, watchdog, or sensor loops.
- [ ] MQTT reconnect republishes state without IR or Sequence increments.
- [ ] OTA remains reachable during ACK wait, acquisition, and model search.
- [ ] Test-16 sensor, recovery, room-light restoration, and safe-output behavior remains.

If these gates fail, retain the TCS Clear-channel ON/OFF verification as the v1
fallback and treat channel estimation as experimental. Test 20 must not be
implemented on a placeholder: it starts only after Test 18 exists and Test 19
has established acceptable thresholds and confidence behavior on hardware.
