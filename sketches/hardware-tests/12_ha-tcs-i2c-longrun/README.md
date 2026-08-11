# Isolated TCS I2C longrun

## Purpose

This standalone hardware test measures the TCS34725 without the cumulative
Test 15/16 runtime. It keeps only the validated WiFi, MQTT, Home Assistant, and
ArduinoOTA base. Its purpose is to distinguish real TCS/I2C/interrupt faults
from interactions with the other terrarium modules. It records RGBC data and
does not estimate the lamp's RGBW state.

Sketch identity: `12_ha-tcs-i2c-longrun.ino - 1r4`

## Wiring and safe outputs

| Signal | Nano 33 IoT pin | Notes |
|---|---:|---|
| TCS34725 SDA/SCL | I2C bus | address `0x29` |
| TCS34725 INT | A7 | `INPUT_PULLUP`, falling-edge interrupt |
| TCS34725 LED | D4 | output LOW, module LED off |

The unused outputs are placed in their known safe states before network startup:
D3 IR LOW, D4 LED LOW, D6 HIGH for effective fan PWM 0%, and D11 relay OFF.
RTC, EEPROM, SHT45, NTC, water level, IR, fans, pump logic, and schedules are not
used.

## Credentials and compile

Copy the local credentials into this folder. The file remains ignored by git:

```powershell
Copy-Item Credentials.h sketches/hardware-tests/12_ha-tcs-i2c-longrun/Credentials.h
$env:SKETCH = "sketches/hardware-tests/12_ha-tcs-i2c-longrun"
.\scripts\check-arduino.ps1
```

The separate HA device uses ID `autoterra_tcs_i2c_longrun` and name
`AutoTerra TCS I2C Longrun`.

## OTA upload

Use the version-selecting `$ArduinoOta` search snippet in
`sketches/system-tests/01_ha-ota-uptime/README.md`, then run:

```powershell
$DeviceIp = "192.168.1.123"
$OtaPassword = "your-ota-password"
$Binary = ".build\sketches_hardware-tests_12_ha-tcs-i2c-longrun\12_ha-tcs-i2c-longrun.ino.bin"

& $ArduinoOta `
    -address $DeviceIp `
    -port 65280 `
    -username arduino `
    -password $OtaPassword `
    -sketch $Binary `
    -upload /sketch `
    -b
```

The installed tool is currently `arduinoOTA.exe` 1.3.0. Its fixed timeout is
about 10 seconds. If it reports `Error flashing the sketch` at that point, wait
for the board, then validate reachability, `TCS Longrun Sketch`, `Reset Cause`,
and uptime before deciding whether the upload failed.

## Home Assistant entities

The sketch constructs exactly 25 ArduinoHA entities and passes capacity `25` to
`HAMqtt`.

| Object ID | Purpose |
|---|---|
| `terrarium_tcs_longrun_uptime_seconds` | uptime |
| `terrarium_tcs_longrun_reset_cause` | SAMD reset cause, including watchdog |
| `terrarium_tcs_longrun_last_watchdog_phase` | reset-retained loop phase for the preceding watchdog reset |
| `terrarium_tcs_longrun_sketch` | sketch identity and revision |
| `terrarium_tcs_longrun_available` | confirmed TCS and A7 interrupt availability |
| `terrarium_tcs_longrun_status` | current state or failure phase |
| `terrarium_tcs_longrun_status_register` | TCS status byte |
| `terrarium_tcs_longrun_interrupt_count` | A7 ISR count |
| `terrarium_tcs_longrun_sample_count` | accepted atomic samples; publish commit marker |
| `terrarium_tcs_longrun_stale_count` | missing-interrupt windows |
| `terrarium_tcs_longrun_i2c_error_count` | failed I2C operations |
| `terrarium_tcs_longrun_recovery_count` | TCS/I2C recovery attempts |
| `terrarium_tcs_longrun_aint_missing_count` | rejected reads without `AINT` |
| `terrarium_tcs_longrun_avalid_missing_count` | rejected reads without `AVALID` |
| `terrarium_tcs_longrun_mqtt_recovery_count` | hard MQTT reinitializations |
| `terrarium_tcs_longrun_wifi_disconnect_count` | transitions away from connected WiFi |
| `terrarium_tcs_longrun_mqtt_disconnect_count` | ArduinoHA transitions away from connected MQTT |
| `terrarium_tcs_longrun_last_error` | operation-specific I2C error |
| `terrarium_tcs_longrun_red_raw` | red ADC count |
| `terrarium_tcs_longrun_green_raw` | green ADC count |
| `terrarium_tcs_longrun_blue_raw` | blue ADC count |
| `terrarium_tcs_longrun_clear_raw` | clear ADC count |
| `terrarium_tcs_longrun_lux` | isolated-test DN40/CPL illuminance |
| `terrarium_tcs_longrun_color_temperature` | Adafruit DN40 CCT |
| `terrarium_tcs_longrun_sample_age_ms` | age of newest accepted sample |

The removed `Sample Record` entity is redundant with the HA export. Revision
1r2 sends empty retained payloads to its old discovery and state topics after
the first MQTT connection, so it disappears without manual broker cleanup.

Measurement values are republished with `force=true` every 10 seconds. RGBC,
lux, and CCT are published first; `Sample Count` is deliberately published last
and is the commit point for correlating a coherent exported sample.

## Measurement and recovery behavior

The TCS runs at `154 ms`, gain `1x`, and `PERS_NONE`. The ISR only increments the
interrupt counter and sets a flag. The loop performs one 9-byte auto-increment
read from status register `0x13` through the RGBC registers. A reading is
accepted only when both `AINT` and `AVALID` are set. Interrupt clear is a checked
I2C operation. If both bits are already set during the stale probe although no
ISR flag arrived, the loop reasserts the pending flag and reports
`TCS_LATCHED_INTERRUPT_RECOVERED` without counting a false stale failure.

Every genuine I2C error contains an operation prefix such as `SAMPLE`,
`SAMPLE_CLEAR`, `STALE_STATUS`, or `CONFIG_ID`. Three consecutive failed sample
cycles or stale windows mark the TCS unavailable. Recovery runs every 10 seconds
and first releases the bus with up to nine SCL pulses plus a STOP before
restarting Wire. The same bus release is used before the initial Wire startup.
`Last Error` retains the most recently observed error for the current boot even
after a successful recovery, so a short fault remains diagnosable. A reboot
starts a new diagnostic session with `NONE`.

Before each potentially blocking loop phase, the sketch writes a compact marker
to SAMD SRAM in a `.noinit` section. SRAM survives a watchdog reset while the
normal startup code does not clear this section. On the next boot, `Last
Watchdog Phase` reports the retained phase only when Reset Cause is
`BOOT_WATCHDOG_RESET`. Other reset causes report `NOT_WATCHDOG_RESET`;
`INVALID_BREADCRUMB` means no valid retained marker was found. Expected phase
values are `IDLE`, `SETUP`, `WIFI`, `OTA`, `MQTT_START`, `MQTT_LOOP`,
`LEGACY_CLEANUP`, `I2C_STARTUP`, `TCS_MEASUREMENT`,
`TCS_STALE_MONITOR`, `TCS_RECOVERY`, `HA_PUBLISH`, and `SERIAL_STATUS`.

WiFi and OTA start first, MQTT second, and I2C only after MQTT has remained
connected for 5 seconds and boot uptime has reached 20 seconds. If WiFi remains
connected but MQTT cannot reconnect for 60 seconds, ArduinoHA and its TCP client
are reinitialized without restarting WiFi or OTA. A SAMD watchdog of about 32
seconds guards the loop and is disabled during OTA transfer and flash apply.
The longer window stays safely above PubSubClient's default 15-second MQTT
socket timeout, so one valid but slow reconnect attempt should not itself reset
the board before the 60-second MQTT recovery can run.

## Lux calculation and data filtering

Only this isolated test uses DN40 IR compensation and CPL:

```text
IR  = max(0, (R + G + B - C) / 2)
CPL = 153.6 ms * 1x / 310
Lux = max(0, (0.136 * R' + G' - 0.444 * B') / CPL)
```

Device and glass factors remain `1.0`; they are not treated as calibrated. For
analysis, discard samples with `C >= 62258` because they are at or above 95% of
the 16-bit clear-channel range. There is intentionally no Clear Utilization,
Measurement Valid, or Sample Record entity. This formula is not copied into the
production or cumulative hardware-test lux path yet.

## Expected Serial output

At 115200 baud, when attached:

```text
AutoTerra isolated TCS I2C/RGBC longrun test
Sketch: 12_ha-tcs-i2c-longrun.ino - 1r4
Safe pins: D3 LOW, D4 LOW, D6 HIGH, D11 relay off
ArduinoOTA ready as ...
MQTT connected; queued TCS longrun republish.
TCS34725 initialization: ok
TCS,sample=...,irq=...,r=...,g=...,b=...,c=...,lux=...,ct_k=...,status=0x11
```

Serial is never required for boot.

## Validation checklist

- [ ] All connected unused actuators remain in their safe OFF states.
- [ ] HA shows exactly 25 entities and no `Sample Record` entity.
- [ ] Sketch identity reads `12_ha-tcs-i2c-longrun.ino - 1r4`.
- [ ] MQTT broker restart republishes state without resetting counters.
- [ ] WiFi and MQTT disconnects increment their separate counters.
- [ ] An MQTT outage longer than 60 seconds increments MQTT Recovery Count
      without a watchdog reset caused by the 15-second socket timeout.
- [ ] OTA remains reachable during measurements and recovery activity.
- [ ] TCS unplugging raises operation-specific errors and eventually availability OFF.
- [ ] TCS reconnect increments recovery count and resumes accepted samples.
- [ ] A latched `AINT` plus `AVALID` without an ISR flag resumes sampling without
      increasing the confirmed stale-failure sequence.
- [ ] `Last Error` remains visible after recovery and resets to `NONE` only on reboot.
- [ ] A controlled bus stall is either released or ends in a watchdog reset with a matching TCS/I2C value in Last Watchdog Phase.
- [ ] Over 12-24 hours, uptime, interrupt count, and sample count remain plausible and monotonic between resets.
- [ ] Export analysis excludes clear values `C >= 62258`.
