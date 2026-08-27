# entity-model.md – Home Assistant entity model

This document defines the initial Home Assistant entity model for the terrarium controller.

The firmware shall use the `arduino-home-assistant` library and MQTT discovery.

## 1. Naming principles

Entity names should be:

- stable,
- lowercase,
- English,
- grouped by function,
- not tied to exact pin numbers.

Suggested device name:

```text
auto_terra
```

Suggested entity prefix:

```text
terrarium_
```

Example:

```text
terrarium_air_temperature
terrarium_fan1_rpm
terrarium_pump_cutoff_active
```

## 2. Sensors

### 2.1 Climate

| Entity | Type | Unit | Direction | Notes |
|---|---|---:|---|---|
| `air_temperature` | Sensor number | °C | Arduino → HA | SHT45 |
| `air_humidity` | Sensor number | % | Arduino → HA | SHT45 |
| `sht45_available` | Binary sensor | - | Arduino → HA | Availability/fault helper |
| `sht45_fault` | Binary sensor | - | Arduino → HA | true on communication/sensor fault |
| `sht45_status` | Sensor text-like | - | Arduino → HA | Diagnostic initialization/measurement status used by staged integration test |

### 2.2 Water temperature

| Entity | Type | Unit | Direction | Notes |
|---|---|---:|---|---|
| `water_temperature_c` | Sensor number | °C | Arduino → HA | NTC |
| `water_temperature_f` | Sensor number | °F | Arduino → HA | NTC |
| `water_temperature_k` | Sensor number | K | Arduino → HA | NTC |
| `water_temp_fault` | Binary sensor | - | Arduino → HA | ADC/thermistor fault |
| `water_temp_status` | Sensor text-like | - | Arduino → HA | Diagnostic ADC/conversion status used by staged integration test |

### 2.3 Water level

| Entity | Type | Unit | Direction | Notes |
|---|---|---:|---|---|
| `water_level_mm` | Sensor number | mm | Arduino → HA | primary value |
| `water_level_warning` | Binary sensor | - | Arduino → HA | One level before critical; detected locally by Arduino. |
| `water_level_sensor_fault` | Binary sensor | - | Arduino → HA | invalid/unavailable sensor |
| `water_fast_drop_warning` | Binary sensor | - | Arduino → HA | lower level reached before 6h stabilization |

Optional diagnostics during setup, calibration, or troubleshooting:

| Entity | Type | Unit | Direction | Notes |
|---|---|---:|---|---|
| `water_level_raw_level` | Sensor number | - | Arduino → HA | Optional internal level diagnostic |

The normal user-facing Home Assistant value is `water_level_mm`. The optional diagnostic values are not required for the regular dashboard unless setup, calibration, or troubleshooting requires them.

### 2.4 Fans

Use one shared fan entity plus separate sensors.

| Entity | Type | Unit | Direction | Notes |
|---|---|---:|---|---|
| `fans` | Fan | % | HA ↔ Arduino | shared control in manual mode |
| `fan_mode` | Select | - | HA ↔ Arduino | AUTO / MANUAL |
| `fan_pwm_percent` | Sensor number | % | Arduino → HA | effective fan output |
| `fan_manual_percent` | Number | % | HA → Arduino | persistent manual setting |
| `fan1_rpm` | Sensor number | rpm | Arduino → HA | tach 1 |
| `fan2_rpm` | Sensor number | rpm | Arduino → HA | tach 2 |
| `fan1_fault` | Binary sensor | - | Arduino → HA | 0 rpm when expected |
| `fan2_fault` | Binary sensor | - | Arduino → HA | 0 rpm when expected |
| `fan_rpm_mismatch_warning` | Binary sensor | - | Arduino → HA | unexpected RPM compared to table |

### 2.5 Light verification

| Entity | Type | Unit | Direction | Notes |
|---|---|---:|---|---|
| `light_red_percent` | Sensor number | % | Arduino → HA | normalized TCS red share |
| `light_green_percent` | Sensor number | % | Arduino → HA | normalized TCS green share |
| `light_blue_percent` | Sensor number | % | Arduino → HA | normalized TCS blue share |
| `light_chromaticity_x` | Sensor number | - | Arduino → HA | approximate CIE 1931 x |
| `light_chromaticity_y` | Sensor number | - | Arduino → HA | approximate CIE 1931 y |
| `light_color_temperature` | Sensor number | K | Arduino → HA | approximate correlated color temperature |
| `light_lux` | Sensor number | lx | Arduino → HA | calculated illuminance |
| `light_expected_state` | Sensor text-like | - | Arduino → HA | UNKNOWN / ON / OFF from the most recent schedule-driven power action; manual IR does not change it |
| `light_actual_state` | Sensor text-like | - | Arduino → HA | UNKNOWN / ON / OFF after directional TCS brightness verification; distinct from RGBW zero |
| `light_mismatch_warning` | Binary sensor | - | Arduino → HA | expected/actual mismatch |
| `light_sensor_fault` | Binary sensor | - | Arduino → HA | TCS unavailable |
| `calibrate_light_off` | Button | - | HA → Arduino | store current Clear as off |
| `calibrate_light_min_on` | Button | - | HA → Arduino | store current Clear as minimum-on |
| `light_allowed_deviation` | Number | % | HA → Arduino | default 5% |

### 2.6 RTC / time / connectivity

| Entity | Type | Unit | Direction | Notes |
|---|---|---:|---|---|
| `rtc_available` | Binary sensor | - | Arduino → HA | DS3231 ok |
| `rtc_time_valid` | Binary sensor | - | Arduino → HA | time usable |
| `last_time_sync_source` | Sensor text-like | - | Arduino → HA | NTP / RTC / RAM / TIMER |
| `last_time_sync_age` | Sensor number | s or min | Arduino → HA | age |
| `sync_time_now` | Button | - | HA → Arduino | manual NTP sync |
| `connection_drop_counter` | Sensor number | count | Arduino → HA | failed/lost HA/MQTT sessions |
| `system_status_text` | Sensor text-like | - | Arduino → HA | allowed because test succeeded |

## 3. Light control entities

| Entity | Type | Direction | Notes |
|---|---|---|---|
| `light_mode` | Select | HA ↔ Arduino | MANUAL / STANDALONE / HA_SCHEDULE |
| `current_light_preset` | Sensor or Select | Arduino → HA / HA ↔ Arduino | design later |
| `light_rgbw_model` | Sensor text-like | Arduino → HA | current internal R,G,B,W steps or UNKNOWN |
| `fade_active` | Binary sensor | Arduino → HA | runtime |
| `fade_progress` | Sensor number | Arduino → HA | optional |
| `fade_status` | Sensor text-like | Arduino → HA | running, complete, cancelled, or model rejection reason |
| `light_schedule_status` | Sensor text-like | Arduino → HA | accepted or rejected mode/schedule action |
| `light_manual_override` | Binary sensor | Arduino → HA | manual action remains active until an accepted schedule trigger |
| `manual_ir_command` | Select | HA → Arduino | selects one named command; selection alone does not transmit |
| `manual_ir_send` | Button | HA → Arduino | queues the selected command |
| `ir_last_command` | Sensor text-like | Arduino → HA | last command actually transmitted |
| `ir_send_status` | Sensor text-like | Arduino → HA | queue/send result |
| `ir_queue_depth` | Sensor number | Arduino → HA | queued command count |
| `ir_queue_overflow_count` | Sensor number | Arduino → HA | rejected full-queue requests |

The manual command select may use short labels when required by ArduinoHA
limits; the command table and last-command sensor retain unambiguous full names.
A test-only queue-sequence button is not part of the production entity model.
The Test 14 raw RGBW target numbers and Start/Cancel buttons are also test-only;
production fades are requested through resolved presets and schedule actions.

### Stand-alone schedule

| Entity | Type | Direction | Notes |
|---|---|---|---|
| `standalone_day_time_hour` | Number | HA → Arduino | or packed UI later |
| `standalone_day_time_minute` | Number | HA → Arduino | |
| `standalone_night_time_hour` | Number | HA → Arduino | |
| `standalone_night_time_minute` | Number | HA → Arduino | |
| `standalone_day_preset` | Select | HA → Arduino | persistent |
| `standalone_night_preset` | Select | HA → Arduino | persistent |
| `standalone_fade_duration` | Number | HA → Arduino | persistent |

### HA schedule trigger

HA sends:

| Entity / action | Type | Direction | Notes |
|---|---|---|---|
| `ha_schedule_target_preset` | Select | HA → Arduino | target |
| `ha_schedule_fade_duration` | Number | HA → Arduino | duration |
| `ha_schedule_trigger_timestamp` | Number or command field | HA → Arduino | timestamp |

Hardware Test 15 uses a test-only `ha_schedule_trigger_now` button that captures
the current RTC time after target and duration are prepared. It does not replace
the production timestamp interface.

When a stand-alone or HA schedule target is a User Preset, the firmware resolves that target through the stored firmware-side RGBW table for User Presets 1-4.

### User Preset RGBW editor

The editor updates the firmware-side RGBW model only. It does not program the lamp-internal User Preset memory; changing the actual lamp preset still requires the original remote-control workflow.

| Entity | Type | Direction | Notes |
|---|---|---|---|
| `user_preset_editor_index` | Select | HA → Arduino | values: USER_1, USER_2, USER_3, USER_4 |
| `user_preset_editor_r` | Number | HA → Arduino | red channel for selected User Preset, range 0..10 |
| `user_preset_editor_g` | Number | HA → Arduino | green channel for selected User Preset, range 0..10 |
| `user_preset_editor_b` | Number | HA → Arduino | blue channel for selected User Preset, range 0..10 |
| `user_preset_editor_w` | Number | HA → Arduino | white channel for selected User Preset, range 0..10 |
| `user_preset_editor_load` | Button | HA → Arduino | optional convenience action to load stored RGBW values for the selected User Preset into the editor entities, if supported |
| `user_preset_editor_save` | Button | HA → Arduino | saves editor R/G/B/W values to the selected User Preset and persists them in EEPROM |

Required workflow:

1. select User Preset 1, 2, 3, or 4,
2. set R/G/B/W values from 0 to 10,
3. save the values to the Arduino.

The exact HA UI can be finalized after firmware entities are working.

## 4. Fan curve entities

Custom MQTT is not used.

Represent curves using individual `Number` entities.

Temperature curve:

```text
fan_temp_p1_x
fan_temp_p1_y
fan_temp_p2_x
fan_temp_p2_y
fan_temp_p3_x
fan_temp_p3_y
fan_temp_p4_x
fan_temp_p4_y
```

Humidity curve:

```text
fan_hum_p1_x
fan_hum_p1_y
fan_hum_p2_x
fan_hum_p2_y
fan_hum_p3_x
fan_hum_p3_y
fan_hum_p4_x
fan_hum_p4_y
```

Default temperature curve:

```text
26 °C -> 0%
28 °C -> 20%
30 °C -> 35%
33 °C -> 50%
```

Default humidity curve:

```text
50 %RH -> 0%
65 %RH -> 20%
75 %RH -> 30%
90 %RH -> 50%
```

## 5. Pump entities

Recommended production model:

| Entity | Type | Direction | Notes |
|---|---|---|---|
| pump_enable | Switch | HA to Arduino | conspicuous maintenance request; persistent only for normal safe ON |
| pump_smart_switch_feedback | Switch | HA to Arduino | mirrored actual smart-switch output; transport feedback, not a safety decision |
| pump_actual_state | Binary sensor | Arduino to HA | latest reported actual output, not D11 level |
| pump_feedback_available | Binary sensor | Arduino to HA | actual feedback received in current MQTT session |
| pump_cutoff_active | Binary sensor | Arduino to HA | local safety cutoff |
| water_sensor_unavailable_warning | Binary sensor | Arduino to HA | show beside maintenance control |
| pump_button_active | Binary sensor | Arduino to HA | D11/relay contact currently pressed |
| pump_control_status | Sensor | Arduino to HA | current safety/feedback state |
| pump_last_command | Sensor | Arduino to HA | latest 200 ms OFF or 600 ms ON action |
| pump_feedback_latency_ms | Sensor | Arduino to HA | pulse start to fresh matching feedback |
| pump_feedback_request_sequence | Sensor | Arduino to HA | HA reassert trigger; monotonic per boot |
| pump_correction_count | Sensor | Arduino to HA | total enforced-safety corrections this boot |
| pump_correction_exhausted | Binary sensor | Arduino to HA | 20-retry episode limit reached |
| pump_lockout_remaining | Sensor | Arduino to HA | remaining seconds of the 20-second lockout |

Pump Smart Switch Feedback is intentionally a normal ArduinoHA switch because
the library has no input-only feedback entity. HA automation owns it in normal
operation; manual changes count as diagnostic injection.

At safe water, feedback changes update actual state without correction. During
enforced local cutoff, fresh ON feedback causes bounded OFF correction. Missing
feedback warns without blind retries. The sensor-failure maintenance override
is nonpersistent and ON requests are rejected during lockout.
## 6. Persistent configuration entities

Values set from Home Assistant and stored in EEPROM:

- light mode
- fan mode
- manual fan percent
- stand-alone schedule
- stand-alone presets
- stand-alone fade duration
- fan curves
- minimum PWM
- temperature warning thresholds
- water level calibration
- pump cutoff level
- maintenance config (MC) request
- light sensor calibration values
- firmware-side RGBW table for User Presets 1-4

## 7. Availability behavior

When a module is unavailable:

- its sensor values should be marked unavailable if the entity supports it,
- a module-specific fault binary sensor should become active,
- current state should be republished after HA reconnect.

Do not clear hardware faults merely because HA or MQTT reconnects.
