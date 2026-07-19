# Test 16: TCS34725 RGBW calibration data collection

Test 16 is a cumulative build based directly on the accepted Test 15 sketch.
It retains the complete water, TCS34725, SHT45, NTC, RTC/NTP, EEPROM, fan,
pump-safety, IR, fade, light-mode, schedule, WiFi/MQTT, watchdog, and ArduinoOTA
runtime behavior. The new calibration runner temporarily owns only the lamp,
RTC polling, and TCS acquisition while armed.

The Test 15 ArduinoHA objects remain available to the retained code. They are
constructed before `HAMqtt`, use null unique IDs, and therefore are not
registered, traversed, discovered, subscribed, or published. `HAMqtt` registers
only the ten calibration entities plus the previously validated `Light
Illuminance` sensor. Existing configuration is loaded from EEPROM, but
the old HA controls cannot be changed while this test sketch is installed.

The goal is to collect synchronized commanded RGBW and measured RGBC pairs
under different daylight and room-light conditions. The exported data can then
be used to decide whether a useful lamp-color estimator is possible. This test
does not implement such an estimator.

## Wiring and retained runtime

Use the established AutoTerra wiring:

| Function | Nano 33 IoT pin | Test behavior |
|---|---|---|
| DS3231 I2C | A4 SDA / A5 SCL | NTP-synchronized RTC time |
| DS3231 INT/SQW | D2 | Test 15 RTC alarm handling outside calibration ownership |
| IR LED driver | D3 | IRremote NEC sender |
| TCS34725 LED | D4 | output LOW, LED off |
| Fan PWM driver | D6 | Test 15 AUTO/MANUAL output and tach monitoring |
| DS3231 32 kHz | D8 | `INPUT_PULLUP` |
| Fan tachometers | D9 / D10 | retained separate Test 15 interrupts |
| Pump relay | D11 | retained local pump safety and fresh-water boot gate |
| NTC | A0 | retained water-temperature measurement |
| Water level | A1 | retained frequency measurement and pump cutoff |
| TCS34725 INT | A7 | `INPUT_PULLUP`, falling-edge ISR |

Test 15 still initializes D6 to effective 0% and D11 to relay off before Serial.
After the delayed I2C/configuration startup, the stored fan configuration is
applied and the pump may run only through the retained fresh-water safety gate.

The IR driver remains the validated D3 transistor circuit. The sketch assumes
the lamp responds to NEC address `0x04`, repeats `0`, and the command table
validated in Test 13. The TCS module LED stays off throughout the experiment.

Before turning `Calibration Arm` on, physically switch the terrarium lamp OFF.
Arming sends POWER, WHITE, POWER to establish the known latent RGBW anchor
`0,0,0,10` while leaving the lamp physically off. The sketch cannot detect an
incorrect starting state reliably enough to repair it.

## Credentials

Copy the already validated local `Credentials.h` into this folder. The file is
ignored by Git. If it is absent, the sketch compiles against
`../../Credentials.example.h` but will not connect with placeholder values.

The WiFi, MQTT, NTP, and OTA values still come from `Credentials.h`. Home
Assistant discovery deliberately uses the separate, stable device identifier
`autoterra_tcs_rgbw_calibration` and device name
`AutoTerra TCS RGBW Calibration`, so this experiment does not reuse the staged
test device from `AUTOTERRA_HA_UNIQUE_ID`.

ArduinoHA does not delete retained discovery topics belonging to older
sketches. Existing staged-test entities may therefore remain in HA until they
are removed separately, but they are not members of this calibration device.

## Test 15 foundation

The startup and recovery path is the accepted Test 15 implementation:

1. put every actuator pin into its safe inactive state before Serial startup,
2. start WiFi, ArduinoOTA, and MQTT before delayed I2C initialization,
3. require MQTT to remain connected for five seconds and at least 20 seconds
   total boot time before recovering the bus and initializing EEPROM,
   SHT45, TCS34725, and DS3231,
4. retain per-device recovery and whole-bus recovery when all I2C devices fail,
5. retain the SAMD watchdog, including safe OTA watchdog handling.

The main loop services WiFi and OTA before MQTT on every pass in Test 16.
Serial still waits for at most the configured short startup timeout and cannot
hold standalone boot indefinitely.

### Calibration-specific health handling

Test 15's normal TCS health probe is paused while calibration owns the lamp.
The runner already consumes every TCS interrupt, so a second ID/status probe
could turn one transient I2C NACK into a false outage and detach A7 during an
otherwise valid exposure. While armed but idle, missing TCS data starts local
10-second recovery without clearing `Calibration Arm`. A real TCS loss during
an active run still aborts safely.

RTC reads are cached at 10-second intervals. Sample UTC advances from the run's
RTC start timestamp using `millis()`, instead of reading the DS3231 for every
sample. Three consecutive cache-read failures are required before RTC is
declared unavailable and normal Test 15 recovery begins.

After a reboot, `Calibration Status` identifies the reset source where the SAMD
hardware reports it:

| Status | Meaning |
|---|---|
| `BOOT_POWER_ON` | normal power-on |
| `BOOT_EXTERNAL_RESET` | reset pin or equivalent external reset |
| `BOOT_SYSTEM_RESET` | software/system reset, including normal sketch replacement |
| `BOOT_WATCHDOG_RESET` | a call blocked long enough for the watchdog to reset the Nano |
| `BOOT_BROWNOUT_RESET` | supply voltage fell below a brownout threshold |
| `ARMED_TCS_RECOVERING` | idle TCS stream went stale; ARM remains set |
| `ARMED_TCS_RECOVERED` | TCS interrupt stream recovered |
| `ABORTED_TCS_STALE` / `ABORTED_TCS_UNAVAILABLE` | confirmed loss during an active run |

## Home Assistant entities

The sketch exposes exactly 11 ArduinoHA entities:

| Object ID | Type | Purpose |
|---|---|---|
| `terrarium_calibration_rtc_status` | Sensor | RTC/NTP state |
| `terrarium_calibration_rtc_time` | Sensor | Fixed-CEST RTC date and time |
| `terrarium_calibration_tcs_available` | Binary sensor | TCS plus A7 interrupt available |
| `terrarium_calibration_arm` | Switch | Non-persistent preparation and schedule enable |
| `terrarium_calibration_start_now` | Button | Starts one run immediately when armed |
| `terrarium_calibration_active` | Binary sensor | A run is active |
| `terrarium_calibration_status` | Sensor | Current phase, completion, or abort reason |
| `terrarium_calibration_room_light_request` | Binary sensor | Desired external room-light state |
| `terrarium_calibration_room_light_ack` | Switch | HA confirms that room light reached the request |
| `terrarium_calibration_sample_record` | Sensor | Complete atomic calibration sample |
| `terrarium_light_lux` | Sensor | Previous-test TCS illuminance in lx, 30 s expiry |

Home Assistant limits an entity state to 255 characters. The versioned compact
record is at most about 112 characters with maximum-width values and is built
in a 192-byte checked buffer. ArduinoHA 2.1.0 accepts the value through
`HASensor::setValue()` and streams the MQTT publication. All Arduino-side values
therefore fit safely in one entity.

The CSV field order is:

```text
v1,run,sample,utc,room,kind,r,g,b,w,sR,sG,sB,sC,lR,lG,lB,lC,satS,satL
```

- `run`: UTC epoch at run start; unique enough for this experiment.
- `sample`: zero-based sample number inside the run.
- `utc`: sample timestamp. The RTC stores fixed CEST, so the sketch subtracts
  two hours for this exported UTC value.
- `room`: acknowledged room-light phase, `1` for ON and `0` for OFF.
- `kind`: `BASE`, channel/pair code, `ALL`, or static preset name.
- `r,g,b,w`: commanded lamp model, each from 0 through 10.
- `sR,sG,sB,sC`: five-sample mean at 24 ms, gain 1x.
- `lR,lG,lB,lC`: five-sample mean at 154 ms, gain 1x.
- `satS,satL`: at least one source sample reached the exposure-specific
  saturation count.

External HA entities such as actual room-light state, outdoor illuminance, and
weather are deliberately not sent to the Arduino. Export them from HA for the
same period and join them to sample records by `utc`. This avoids making the
hardware run depend on HA feeding environmental data back over MQTT.

Before a multi-day run, ensure Home Assistant Recorder includes the sample
entity and retains history for the full experiment duration. The compact text
sensor is intended for History CSV export, not long-term-statistics graphs.

## Autonomous sequence

Arming is RAM-only and is cleared by reboot, MQTT loss, OTA, explicit disarm,
or any run abort. While armed, runs start at fixed RTC times 00:00, 06:00,
12:00, and 18:00, at most once per slot and boot. `Start Now` runs the same
sequence immediately.

Each run requests room light ON first and OFF second. An HA automation or the
operator must set `Calibration Room Light ACK` to the requested value after the
real light has changed. A stale matching ACK is not accepted: the ACK command
must occur after each request. After 60 seconds without ACK, only that room
phase is skipped.

For each acknowledged room-light phase, the sketch measures:

1. lamp-OFF baseline,
2. R, G, B, and W separately from step 1 to 10 and back to 1,
3. RG, RB, RW, GB, GW, and BW together from step 1 to 10,
4. all four channels together from step 1 to 10,
5. each channel pair at unequal points 2/8, 5/10, and 8/2,
6. P1-P4 and the six static RED, LIGHT_BLUE, PURPLE, WHITE, YELLOW, BLUE presets.

There are 175 samples per acknowledged room phase. At each stable lamp state,
the sketch waits 250 ms, discards two complete integrations, averages the next
five, and repeats this for both integration times. Relative IR commands retain
the validated 200 ms minimum spacing. A full two-phase run is expected to take
roughly 10-15 minutes, with some variation from IR transitions and networking.

Every phase and every abort leaves the terrarium lamp OFF. The room-light
request is also returned to OFF at completion. MQTT loss aborts immediately;
OTA start aborts and switches the lamp off before flashing. All operation is
`millis()`/event driven so MQTT and `ArduinoOTA.poll()` remain serviced.

## Home Assistant handshake example

The request entity is only a request. A Home Assistant automation should:

1. react to the request changing,
2. switch the real room light to the requested state,
3. wait until that state is confirmed,
4. set the ACK switch to the same state.

Do not create an automation that mirrors retained state during MQTT reconnect
without a new request transition. A calibration run itself never resumes after
MQTT loss; it must be armed again.

## Compile

```powershell
$env:SKETCH = "hardware-tests/ha-tcs-rgbw-calibration"
.\scripts\check-arduino.ps1
```

## OTA upload on Windows

Locate `arduinoOTA.exe` in the shared or classic Arduino toolchain:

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
$Binary = ".build\hardware-tests_ha-tcs-rgbw-calibration\ha-tcs-rgbw-calibration.ino.bin"

& $ArduinoOta `
    -address $DeviceIp `
    -port 65280 `
    -username arduino `
    -password $OtaPassword `
    -sketch $Binary `
    -upload /sketch `
    -b
```

## Validation checklist

- [ ] Exactly 11 entities are discovered, including the previous `Light Illuminance` entity.
- [ ] WiFi, OTA, and MQTT become reachable before I2C initialization begins.
- [ ] Test 15 fan AUTO/MANUAL behavior, RPM monitoring, and fallback remain active.
- [ ] Test 15 pump safety, water cutoff, and fresh-water boot gate remain active.
- [ ] EEPROM, SHT45, NTC, water, RTC, and I2C recovery continue without old HA entities.
- [ ] TCS availability and ARM remain stable for an extended armed-idle period.
- [ ] A transient idle TCS recovery does not clear Calibration Arm.
- [ ] Any reboot reports a useful `BOOT_*` reset cause before re-arming.
- [ ] RTC synchronizes through NTP and advances without alarms.
- [ ] D4 remains LOW and the TCS module LED remains off.
- [ ] Arming from a physically OFF lamp leaves it OFF with a known white anchor.
- [ ] Start Now requests room ON, then room OFF, and requires a fresh ACK each time.
- [ ] A missing ACK skips only its room phase after 60 seconds.
- [ ] Sample records parse into exactly 20 CSV fields and remain below 255 characters.
- [ ] Short and long RGBC means change plausibly with RGBW targets.
- [ ] Saturation flags identify clipped short or long exposures.
- [ ] Fixed RTC slots start at most one run each.
- [ ] MQTT loss aborts, disarms, and leaves lamp/request OFF.
- [ ] OTA works during ACK wait, IR transitions, and TCS acquisition.
- [ ] HA History export can be joined to room, outdoor-light, and weather data by UTC.

## Source constraints

The 255-character state limit is defined by Home Assistant Core as
`MAX_LENGTH_STATE_STATE = 255`. The two TCS integration modes, raw RGBC data,
and interrupt behavior follow the TCS34725 datasheet and the installed Adafruit
TCS34725 library's interrupt example.
