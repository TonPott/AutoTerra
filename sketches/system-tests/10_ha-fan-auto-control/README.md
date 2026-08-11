# HA AUTO fan integration

Test 10 keeps all behavior from Test 9 and adds local AUTO fan control from the
SHT45 air temperature and humidity measurements. The test stays non-blocking so
OTA, MQTT, RTC alarms, sensor publication, and tach measurement continue while
AUTO mode is active.

## Wiring and assumptions

All Test 9 wiring remains unchanged:

```text
D6 -> 2.2 kOhm -> 2N3904 base
2N3904 emitter -> common GND
2N3904 collector -> shared fan PWM node
shared fan PWM node -> 2.2 kOhm -> +5 V
both fan blue PWM wires -> shared fan PWM node
both fan yellow wires -> +5 V
both fan black wires -> common GND
fan 1 green tach -> D9 with separate 10 kOhm pull-up to 3.3 V
fan 2 green tach -> D10 with separate 10 kOhm pull-up to 3.3 V
```

The SHT45 remains on the shared I2C bus at the validated `0x44` address. Test 10
uses the same sketch-local `Credentials.h` fields as Test 9.

Safety notes:

- Never connect the +5 V shared fan PWM node directly to a Nano GPIO.
- Tach pull-ups must go to 3.3 V, not 5 V.
- The fan supply must support both fans and their startup current.
- The sketch boots in `MANUAL` mode with effective 0% so a restart does not
  unexpectedly start the fans.

## Runtime behavior

- `fan_mode` selects `AUTO` or `MANUAL`.
- The `Terrarium Fans` fan entity remains the direct manual control. Any ON/OFF
  or percentage command through it switches the test back to `MANUAL`.
- `fan_manual_percent` stores the manual command. Values from 1% through 9% are
  clamped to the 10% minimum; 0% remains off.
- AUTO mode evaluates the SHT45 temperature and humidity curves locally. The
  higher computed percent wins.
- AUTO output is recalculated only after a new SHT45 measurement, when AUTO is
  selected, or when SHT45 enters the fallback path. It does not trigger extra
  SHT45 reads between the 30 s measurement intervals.
- If SHT45 is unavailable or no valid reading exists, AUTO uses the 50% fallback
  and publishes `Fan Auto Fallback` as ON.
- MANUAL mode remains manual during SHT45 or I2C errors.
- Tach RPM is measured independently every 2 s for diagnostics and per-fan
  faults; RPM does not feed the AUTO curve. MQTT reconnect publication and OTA
  behavior remain as in Test 9.

## AUTO curves

The production firmware will later expose/persist fan curves. Test 10 uses fixed
starter curves so the AUTO path can be validated first.

Temperature curve:

| Air temperature | Fan output |
|---:|---:|
| below 22.0 °C | 0% |
| 28.0 °C | 30% |
| 32.0 °C | 50% |
| 35.0 °C and above | 70% |

Humidity curve:

| Relative humidity | Fan output |
|---:|---:|
| below 75% | 0% |
| 85% | 20% |
| 90% | 50% |
| 98% and above | 80% |

Between points, output is linearly interpolated. Any non-zero output below 10%
is clamped to 10%.

## Home Assistant entities

Test 10 explicitly allocates 38 ArduinoHA entity slots: the 33 entities from
Test 9 plus these five entities:

| Object ID | Type | Meaning |
|---|---|---|
| `terrarium_fan_mode` | Select | `AUTO` / `MANUAL` mode command and state |
| `terrarium_fan_manual_percent` | Number | Stored manual fan percent |
| `terrarium_fan_auto_target_percent` | Sensor | Current AUTO output after curve/fallback/minimum handling |
| `terrarium_fan_min_pwm_percent` | Sensor | Fixed 10% minimum PWM used by this test |
| `terrarium_fan_auto_fallback` | Binary sensor | ON when AUTO uses the 50% SHT45 fallback |

Existing fan entities remain:

| Object ID | Type | Meaning |
|---|---|---|
| `terrarium_fans` | Fan | Shared fan output; commands switch to MANUAL |
| `terrarium_fan_pwm_percent` | Sensor | Actual effective fan output in percent |
| `terrarium_fan1_rpm` | Sensor | Fan 1 tach speed |
| `terrarium_fan2_rpm` | Sensor | Fan 2 tach speed |
| `terrarium_fan1_fault` | Binary sensor | Fan 1 below 100 RPM at 7% or higher |
| `terrarium_fan2_fault` | Binary sensor | Fan 2 below 100 RPM at 9% or higher |

## Expected Serial output

With Serial attached, expect lines like:

```text
AutoTerra hardware test 10: AUTO fan control and SHT45 fallback
FAN,mode=AUTO,effective=50%,arduino_pwm=128,auto_target=50,fallback=0
STATUS,uptime_s=120,...,fan_mode=AUTO,fan_pwm=50,fan_auto_target=50,fan_auto_fallback=0
```

Serial is optional. Setup waits only briefly and never blocks forever for Serial.

## Compile and OTA upload

Compile locally:

```powershell
$env:SKETCH = "sketches/system-tests/10_ha-fan-auto-control"
.\scripts\check-arduino.ps1
```

The resulting binary is under `.build\sketches_system-tests_10_ha-fan-auto-control\`.

Find `arduinoOTA.exe` with one of these commands:

```powershell
Get-ChildItem "$env:LOCALAPPDATA\Arduino15" -Recurse -Filter arduinoOTA.exe
Get-ChildItem $env:AUTOTERRA_ARDUINO_HOME -Recurse -Filter arduinoOTA.exe
```

Upload over OTA:

```powershell
& "<path-to-arduinoOTA.exe>" -address <ota-host-or-ip> -port 65280 -username arduino -password "<ota-password>" -sketch ".build\sketches_system-tests_10_ha-fan-auto-control\10_ha-fan-auto-control.ino.bin" -upload /sketch -b
```

Use the configured OTA host name from `AUTOTERRA_OTA_HOSTNAME` when mDNS name
resolution is available.

## Validation checklist before Test 11

- Sketch boots and stays reachable with Serial detached.
- All 38 entities are discovered.
- Boot state is `MANUAL`, fans are off, and RPM reports 0 rpm after spin-down.
- Manual fan ON/OFF and percentage control still work as in Test 9.
- Manual commands through `Terrarium Fans` switch `fan_mode` to `MANUAL`.
- Manual values from 1% through 9% are reported/applied as 10%; 0% remains off.
- Selecting `AUTO` computes a fan output from the current SHT45 values.
- Raising humidity or temperature changes `Fan Auto Target` and `Fan PWM` in the
  expected direction.
- With SHT45 unavailable in AUTO mode, `Fan Auto Fallback` turns ON and fan PWM
  becomes 50%.
- With SHT45 unavailable in MANUAL mode, manual output remains unchanged.
- Reconnecting SHT45 clears fallback after a valid measurement and returns to
  curve-based AUTO output.
- MQTT restart restores fan mode, manual percent, AUTO target, fallback state,
  RPM, and fault values.
- OTA remains usable while AUTO mode is active.
- Test 9 tach/fault behavior and all earlier sensor/RTC/IR functions continue.