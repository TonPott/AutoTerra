# HA EEPROM persistence integration

Test 11 keeps all behavior from Test 10 and adds AT24C32 persistence through
`JC_EEPROM`. The goal is to validate the production persistence pattern with a
small, testable data surface before storing larger light, fan-curve, and pump
configuration blobs.

## Wiring and assumptions

All Test 10 wiring remains unchanged. The EEPROM is the AT24C32 on the DS3231
module and shares the existing I2C bus:

```text
A4 / SDA -> DS3231 + AT24C32 + SHT45 + TCS34725 SDA
A5 / SCL -> DS3231 + AT24C32 + SHT45 + TCS34725 SCL
AT24C32 expected I2C address -> 0x57
```

The previous standalone RTC/EEPROM test verified AT24C32 read/write at address
`0x57`. This staged HA test uses the beginning of the AT24C32 address space:

| Offset | Blob |
|---:|---|
| `0x0000` | Config blob |
| `0x0100` | Runtime blob |

Do not run this test on an EEPROM whose first pages must be preserved.

## Persistence model

The test follows the production rule:

```text
RAM is the active runtime source of truth.
EEPROM is only the boot source and persistent backup.
```

Both blobs use a minimal header:

```text
magic
version
length
```

There is no CRC, matching the v1 design decision.

## Stored values

Config blob:

- `fan_mode`
- `fan_manual_percent`
- `fan_min_pwm_percent`

Runtime blob:

- `eeprom_boot_count`

The runtime blob is read and incremented once after EEPROM becomes available.
The config blob is written only when a Home Assistant fan command changes a
persistent value or when the EEPROM save/defaults button is pressed.

This immediate write behavior is intentional for this hardware test because it
makes EEPROM failures visible right after a command. Production firmware should
update RAM immediately, mark config dirty, and batch normal config writes after a
10 minute dirty interval without a manual save button.

## Runtime behavior

- If the config blob is valid, it is copied into RAM and applied.
- If the config blob is missing or invalid, the sketch uses safe defaults:
  `MANUAL`, `0%`, minimum PWM `10%`.
- If EEPROM is unavailable, the sketch continues with RAM values and publishes an
  EEPROM status instead of blocking OTA/MQTT.
- Manual fan commands, manual percent changes, and mode changes write the config
  blob immediately.
- The `EEPROM Save Config` button writes the current RAM config.
- The `EEPROM Reload Config` button reloads the config blob from EEPROM and
  applies it if valid.
- The `EEPROM Defaults` button restores safe defaults in RAM and writes them.

## Home Assistant entities

Test 11 explicitly allocates 46 ArduinoHA entity slots: the 38 entities from
Test 10 plus these eight entities:

| Object ID | Type | Meaning |
|---|---|---|
| `terrarium_eeprom_available` | Binary sensor | AT24C32 address/`JC_EEPROM.begin()` succeeded and the last EEPROM transfer did not fail |
| `terrarium_eeprom_config_valid` | Binary sensor | Config blob header is valid |
| `terrarium_eeprom_status` | Sensor | Text-like last EEPROM operation/status |
| `terrarium_eeprom_boot_count` | Sensor | Runtime boot counter stored in EEPROM |
| `terrarium_eeprom_write_count` | Sensor | Successful writes during this boot |
| `terrarium_eeprom_save_config` | Button | Save current RAM config to EEPROM |
| `terrarium_eeprom_reload_config` | Button | Reload config blob from EEPROM |
| `terrarium_eeprom_defaults` | Button | Restore safe defaults and write them |

## EEPROM status values

| Status | Meaning |
|---|---|
| `STARTING` | Initial value before EEPROM setup has run. |
| `I2C_INITIALIZING` | I2C startup/retry is preparing all I2C modules. |
| `I2C_BUS_RECOVERING` | Runtime I2C recovery is reinitializing the I2C subsystem. |
| `I2C_BUS_STUCK` | I2C recovery could not release the bus. |
| `ADDRESS_MISSING` | The AT24C32 did not acknowledge address `0x57`. |
| `BEGIN_FAILED` | `JC_EEPROM.begin()` failed even though the address responded. |
| `EEPROM_UNAVAILABLE` | A read/write was requested while the EEPROM was marked unavailable. |
| `CONFIG_LOADED` | A valid config blob was read and applied to RAM. |
| `CONFIG_VALID` | A valid config blob was read without applying it. |
| `CONFIG_INVALID_DEFAULTS` | EEPROM was readable, but the config header was missing/invalid; safe RAM defaults are used. |
| `CONFIG_READ_ERROR` | Reading the config blob failed; `EEPROM Available` is set OFF. |
| `CONFIG_WRITE_ERROR` | Writing the config blob failed; write count is not incremented and `EEPROM Available` is set OFF. |
| `CONFIG_SAVED_BUTTON` | The HA save button wrote the current RAM config successfully. |
| `CONFIG_SAVED_FAN_STATE` | HA fan state command wrote config successfully. |
| `CONFIG_SAVED_FAN_SPEED` | HA fan speed command wrote config successfully. |
| `CONFIG_SAVED_FAN_MODE` | HA fan preset/mode command wrote config successfully. |
| `CONFIG_SAVED_MANUAL_PERCENT` | HA manual percent command wrote config successfully. |
| `DEFAULTS_SAVED` | The HA defaults button restored defaults in RAM and wrote them successfully. |
| `RUNTIME_SAVED` | Runtime blob, currently boot count, was written successfully. |
| `RUNTIME_READ_ERROR` | Reading the runtime blob failed; `EEPROM Available` is set OFF. |
| `RUNTIME_WRITE_ERROR` | Writing the runtime blob failed; write count is not incremented and `EEPROM Available` is set OFF. |

`EEPROM Config Valid` describes only the config blob header. A disconnected or
failed EEPROM will set it OFF, but an empty EEPROM with a readable bus is shown as
available plus `CONFIG_INVALID_DEFAULTS`.

## Expected Serial output

With Serial attached, expect lines like:

```text
AutoTerra hardware test 11: AT24C32 EEPROM persistence
EEPROM,status=CONFIG_LOADED
EEPROM,status=RUNTIME_SAVED
STATUS,uptime_s=120,...,eeprom_available=1,eeprom_config_valid=1,eeprom_status=RUNTIME_SAVED,eeprom_boot_count=3,eeprom_write_count=1
```

Serial remains optional. Setup waits only briefly and never blocks forever for
Serial.

## Compile and OTA upload

Compile locally:

```powershell
$env:SKETCH = "sketches/system-tests/11_ha-eeprom-persistence"
.\scripts\check-arduino.ps1
```

The resulting binary is under `.build\sketches_system-tests_11_ha-eeprom-persistence\`.

Find `arduinoOTA.exe` with one of these commands:

```powershell
Get-ChildItem "$env:LOCALAPPDATA\Arduino15" -Recurse -Filter arduinoOTA.exe
Get-ChildItem $env:AUTOTERRA_ARDUINO_HOME -Recurse -Filter arduinoOTA.exe
```

Upload over OTA:

```powershell
& "<path-to-arduinoOTA.exe>" -address <ota-host-or-ip> -port 65280 -username arduino -password "<ota-password>" -sketch ".build\sketches_system-tests_11_ha-eeprom-persistence\11_ha-eeprom-persistence.ino.bin" -upload /sketch -b
```

Use the configured OTA host name from `AUTOTERRA_OTA_HOSTNAME` when mDNS name
resolution is available.

## Validation checklist before Test 12

- Sketch boots and stays reachable with Serial detached.
- All 46 entities are discovered.
- `EEPROM Available` becomes ON when the I2C subsystem initializes, turns OFF after EEPROM transfer errors, and returns ON after a successful runtime reprobe.
- First run with an empty/invalid config uses `MANUAL`, `0%`, and minimum PWM
  `10%` without blocking other functions.
- Changing `fan_mode` or `fan_manual_percent` increments `EEPROM Write Count` and
  updates `EEPROM Status`.
- After restart, the last saved fan mode/manual percent is restored.
- `EEPROM Boot Count` increments once per restart.
- `EEPROM Reload Config` reloads and applies the stored config.
- `EEPROM Defaults` restores `MANUAL`, `0%`, minimum PWM `10%`, writes it, and
  the restored defaults survive restart.
- MQTT restart republishes EEPROM availability, config validity, status, boot
  count, and write count.
- OTA remains usable after EEPROM read/write operations.
- Test 10 AUTO/fallback behavior and all earlier sensor/RTC/IR functions continue.
