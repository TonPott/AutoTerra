# Test 16: TCS34725 RGBW calibration data collection

Test 16 is a cumulative build based directly on the accepted Test 15 sketch.
It retains the complete water, TCS34725, SHT45, NTC, RTC/NTP, EEPROM, fan,
pump-safety, IR, fade, light-mode, schedule, WiFi/MQTT, watchdog, and ArduinoOTA
runtime behavior. The new calibration runner temporarily owns only the lamp,
RTC polling, and TCS acquisition while armed.

The Test 15 ArduinoHA objects remain available to the retained code. They are
constructed before `HAMqtt`, use null unique IDs, and therefore are not
registered, traversed, discovered, subscribed, or published. `HAMqtt` registers
only the ten calibration controls/data entities, the previously validated
`Light Illuminance` sensor, and `Calibration Sketch`: exactly 12 entities.
Existing configuration is loaded from EEPROM, but the old HA controls cannot be
changed while this test sketch is installed.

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

`Calibration Arm` may be enabled while the terrarium lamp is physically ON or
OFF. Arming first toggles POWER as a probe and uses the signed TCS clear-channel
change to identify the resulting real state. It verifies ON before sending
WHITE, waits for a fresh settled sample to establish the latent RGBW anchor
`0,0,0,10`, and finally toggles and verifies physical OFF. An ambiguous or timed
out brightness change aborts without a second blind POWER toggle.

## Credentials

Copy the already validated local `Credentials.h` into this folder. The file is
ignored by Git. If it is absent, the sketch compiles against
`../../../Credentials.example.h` but will not connect with placeholder values.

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
5. hard-reinitialize ArduinoHA and its TCP client after 60 seconds of failed MQTT
   reconnects while leaving WiFi and OTA running,
6. retain the SAMD watchdog and safe OTA handling, now with an approximately
   32-second interval above PubSubClient's 15-second socket timeout.

The main loop services WiFi and OTA before MQTT on every pass in Test 16.
Serial still waits for at most the configured short startup timeout and cannot
hold standalone boot indefinitely.

### Calibration-specific health handling

Test 15's normal TCS health probe is paused while calibration owns the lamp.
Normal Test-16 acquisition and calibration exposures both read STATUS and RGBC
atomically in one 9-byte transaction and accept a sample only with `AINT` and
`AVALID`; interrupt clear is checked separately. The TCS status latch may recover
a missed software pending flag, but it does not count as proof that the physical
A7 interrupt path is working.

A separate ISR counter provides that proof. `Calibration TCS Available` requires
a real A7 falling edge within the last two seconds. Register-poll fallback samples
remain useful for idle diagnostics and lux publication, but cannot arm or start
the calibration. Loss of the hardware heartbeat during arming, while armed, or
during an active run aborts lamp ownership safely.

One or two consecutive TCS transport/stale failures remain diagnostic events;
three confirmed failures mark the sensor unavailable. Idle recovery retries at
10-second intervals. A confirmed transport loss during arming or an active run
also aborts safely.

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
| `ARM_REJECTED_TCS_INTERRUPT` / `START_REJECTED_TCS_INTERRUPT` | no recent real falling edge from the A7 ISR; no IR command is sent |
| `ABORTED_TCS_INTERRUPT_STALE` | the real A7 ISR heartbeat stopped during lamp ownership |
| `ARMING_POWER_PROBE` / `ARMING_VERIFY_PROBE` | determine the state after the first POWER probe |
| `ARMING_PROBE_FOUND_ON` / `ARMING_PROBE_FOUND_OFF` | probe result was unambiguous |
| `ARMING_VERIFY_ON` / `ARMING_ON_VERIFIED` | turn on when needed and verify the positive TCS change |
| `ARMING_WAIT_WHITE_SAMPLE` / `ARMING_WHITE_ANCHORED` | establish the known white RGBW anchor |
| `ARMING_VERIFY_OFF` / `ARMED` | verify that arming ends with the lamp physically off |
| `ARM_FAILED_POWER_PROBE` / `ARM_FAILED_ON_VERIFY` | power-state change was ambiguous or contrary to expectation |
| `ARM_FAILED_WHITE_SAMPLE` / `ARM_FAILED_OFF_VERIFY` | no fresh white sample or no verified final OFF transition |
| `ABORTED_TCS_STALE` / `ABORTED_TCS_UNAVAILABLE` | confirmed loss during an active run |
| `ABORTED_TCS_READ_FAILED` / `ABORTED_TCS_CONFIG_FAILED` | confirmed acquisition or exposure-configuration failure |

## Home Assistant entities

The sketch exposes exactly 12 ArduinoHA entities:

| Object ID | Type | Purpose |
|---|---|---|
| `terrarium_calibration_rtc_status` | Sensor | RTC/NTP state |
| `terrarium_calibration_rtc_time` | Sensor | Fixed-CEST RTC date and time |
| `terrarium_calibration_tcs_available` | Binary sensor | TCS plus a real A7 ISR edge within the last two seconds |
| `terrarium_calibration_arm` | Switch | Non-persistent preparation and schedule enable |
| `terrarium_calibration_start_now` | Button | Starts one run immediately when armed |
| `terrarium_calibration_active` | Binary sensor | A run is active |
| `terrarium_calibration_status` | Sensor | Current phase, completion, or abort reason |
| `terrarium_calibration_room_light_request` | Binary sensor | Desired external room-light state |
| `terrarium_calibration_room_light_ack` | Switch | HA confirms that room light reached the request |
| `terrarium_calibration_sample_record` | Sensor | Complete atomic calibration sample |
| `terrarium_light_lux` | Sensor | Previous-test TCS illuminance in lx, 30 s expiry |
| `terrarium_calibration_sketch` | Sensor | Exact sketch filename and revision, published at boot/reconnect |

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

Every completed phase leaves the terrarium lamp OFF. An abort also sends OFF
when the runner still knows the lamp is ON. If TCS evidence is insufficient to
know the real state, it deliberately avoids another blind toggle, publishes the
lamp state as `UNKNOWN`, and requires inspection before the next arm attempt.
The next arm attempt probes the state again. The room-light request is returned
to OFF at completion. MQTT loss aborts immediately; OTA start aborts before
flashing. All operation is `millis()`/event driven so MQTT and
`ArduinoOTA.poll()` remain serviced.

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
$env:SKETCH = "sketches/system-tests/16_ha-tcs-rgbw-calibration"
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
$Binary = ".build\sketches_system-tests_16_ha-tcs-rgbw-calibration\16_ha-tcs-rgbw-calibration.ino.bin"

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

- [ ] Exactly 12 entities are discovered, including `Light Illuminance` and
      `Calibration Sketch`.
- [ ] Sketch identity reads `16_ha-tcs-rgbw-calibration.ino - 16r6`.
- [ ] WiFi, OTA, and MQTT become reachable before I2C initialization begins.
- [ ] Test 15 fan AUTO/MANUAL behavior, RPM monitoring, and fallback remain active.
- [ ] Test 15 pump safety, water cutoff, and fresh-water boot gate remain active.
- [ ] EEPROM, SHT45, NTC, water, RTC, and I2C recovery continue without old HA entities.
- [ ] TCS availability and ARM remain stable for an extended armed-idle period.
- [ ] With A7 connected, the real interrupt heartbeat remains healthy and normal
      acquisition continues at the expected rate.
- [ ] Disconnecting only A7 makes `Calibration TCS Available` turn off after
      two seconds even if register-poll fallback still obtains RGBC/lux data.
- [ ] With the A7 heartbeat absent, Arm and Start Now reject without sending IR.
- [ ] Losing A7 during arming, armed idle, or a run reports
      `ABORTED_TCS_INTERRUPT_STALE`, releases ownership, and leaves no run active.
- [ ] One or two transient TCS failures do not drop availability; the third
      consecutive failure does, and reconnect recovery restores acquisition.
- [ ] With a recent hardware heartbeat, a latched valid TCS status recovers a
      missed software pending flag without a false transport outage.
- [ ] Any reboot reports a useful `BOOT_*` reset cause before re-arming.
- [ ] RTC synchronizes through NTP and advances without alarms.
- [ ] D4 remains LOW and the TCS module LED remains off.
- [ ] Arming from physically ON and physically OFF both establishes the white
      anchor and ends with a verified physical OFF state.
- [ ] An ambiguous TCS power delta aborts without a follow-up blind POWER toggle.
- [ ] Start Now requests room ON, then room OFF, and requires a fresh ACK each time.
- [ ] A missing ACK skips only its room phase after 60 seconds.
- [ ] Sample records parse into exactly 20 CSV fields and remain below 255 characters.
- [ ] Short and long RGBC means change plausibly with RGBW targets.
- [ ] Saturation flags identify clipped short or long exposures.
- [ ] Fixed RTC slots start at most one run each.
- [ ] MQTT loss aborts and disarms; an outage beyond 60 seconds hard-recovers MQTT
      while WiFi and OTA remain reachable.
- [ ] OTA works during ACK wait, IR transitions, and TCS acquisition.
- [ ] HA History export can be joined to room, outdoor-light, and weather data by UTC.

A SAMD `Wire` call still has no portable transaction timeout in the installed
core. If the peripheral holds the bus inside such a call, the approximately
32-second watchdog remains the last resort and resets the whole controller.
`BOOT_WATCHDOG_RESET` distinguishes this case from an MQTT-only recovery, but
Test 16 does not publish the loop-phase breadcrumb used by isolated Hardware
Test 12; use that test when the blocking I2C phase itself must be localized.

## Source constraints

The 255-character state limit is defined by Home Assistant Core as
`MAX_LENGTH_STATE_STATE = 255`. The two TCS integration modes, raw RGBC data,
and interrupt behavior follow the TCS34725 datasheet and the installed Adafruit
TCS34725 library's interrupt example.
