# HA lamp TCS verification

## Purpose

This is staged Home Assistant integration Test 6. It retains all validated
behavior from Test 5 and verifies each scheduled IR toggle with the TCS34725.

- 07:00: send the NEC toggle, expect ON, verify a positive brightness jump.
- 15:00: send the NEC toggle, expect OFF, verify a negative brightness jump.
- Publish the schedule-derived expected state and the TCS-verified actual state
  as separate Home Assistant sensors.
## Validation result

Test 6 passed on hardware for both scheduled transitions. The expected Home
Assistant state, TCS-verified actual state, and physically observed lamp state
agreed for ON and OFF. The initial verification threshold required no patch.

The actual state starts as UNKNOWN. This test deliberately does not classify
lamp state from one absolute brightness reading at boot because daylight and
room lighting can produce false results. It requires a directional change
around the known IR event.

## Credentials

Copy the validated local Test 5 credentials into this sketch folder:

    Copy-Item sketches/system-tests/05_ha-rtc-ir-toggle/Credentials.h sketches/system-tests/06_ha-lamp-tcs-verification/Credentials.h

Credentials.h remains ignored by Git. No new fields are required.

## Wiring

Wiring is unchanged from Test 5:

- water-level frequency output -> A1,
- TCS34725 SDA/SCL -> A4/A5,
- TCS34725 LED control -> D4, held LOW,
- TCS34725 open-drain INT -> A7 with INPUT_PULLUP,
- DS3231 SDA/SCL -> A4/A5,
- DS3231 INT/SQW -> D2 with INPUT_PULLUP,
- D3 -> 2.2 kohm -> separate 2N3904 base,
- 2N3904 emitter -> common GND,
- Nano 3V3 -> 120 ohm -> IR LED anode,
- IR LED cathode -> 2N3904 collector.

Aim the IR LED at the lamp receiver and place the TCS34725 where the lamp causes
a clear, repeatable brightness change. Keep the TCS module LED off so it does
not contaminate the measurement.

## Verification algorithm

Immediately before IRremote sends the toggle, the sketch records:

- latest TCS Clear value,
- latest calculated lux,
- TCS reading sequence number.

After sending, the loop waits without blocking. Verification uses the first new
TCS reading available at least three seconds after the command.

The required Clear change is the larger of:

- 20 percent of the pre-command Clear value,
- 100 Clear counts.

Expected ON succeeds when:

    current_clear - baseline_clear >= threshold

Expected OFF succeeds when:

    current_clear - baseline_clear <= -threshold

If no new TCS reading arrives within ten seconds, verification fails as
LAMP_VERIFY_NO_TCS_DATA. A missing TCS sensor at send time reports
LAMP_VERIFY_NO_TCS.

The constants are intentionally conservative starting values. The first
hardware run should record the Serial baseline, delta, and threshold at both
alarm times. Adjust them only if the measured separation shows that the current
values are too strict or too permissive.

No delay call or blocking sensor read is added. The only synchronous section is
the short NEC frame transmission already validated in Test 5.

## Home Assistant entities

| Object ID | Meaning |
|---|---|
| terrarium_light_expected_state | UNKNOWN, ON, or OFF from the schedule |
| terrarium_light_actual_state | UNKNOWN, ON, or OFF after TCS verification |

Actual state changes to UNKNOWN while a verification is pending. It changes to
ON or OFF only after a directional Clear jump passes the threshold. A failed
verification leaves actual state UNKNOWN.

The RTC status sensor reports one of:

- LAMP_ON_VERIFIED,
- LAMP_OFF_VERIFIED,
- LAMP_ON_VERIFY_FAILED,
- LAMP_OFF_VERIFY_FAILED,
- LAMP_VERIFY_NO_TCS,
- LAMP_VERIFY_NO_TCS_DATA.

MQTT reconnect republishes both expected and actual state without sending IR or
starting another verification.

## Expected Serial output

At startup:

    AutoTerra hardware test 6: TCS lamp-state verification
    IR,lamp_expected_state=UNKNOWN
    TCS,lamp_actual_state=UNKNOWN

After the 07:00 command:

    TCS,lamp_verify_started,expected=ON,baseline_clear=...,baseline_lux=...
    IR,protocol=NEC,address=0x4,command=0x40,repeats=0,expected_state=ON
    TCS,lamp_verify_result,expected=ON,baseline_clear=...,current_clear=...,clear_delta=...,threshold=...,lux_delta=...,result=VERIFIED
    RTC,status=LAMP_ON_VERIFIED
    TCS,lamp_actual_state=ON

After the 15:00 command the Clear and lux deltas should be negative and the
result should be LAMP_OFF_VERIFIED with actual state OFF.

Serial remains optional.

## Compile command

    $env:SKETCH = "sketches/system-tests/06_ha-lamp-tcs-verification"
    ./scripts/check-arduino.ps1

## OTA upload on Windows

Locate arduinoOTA.exe as documented by the previous stages, then upload:

    $DeviceIp = "192.168.1.123"
    $OtaPassword = "your-ota-password"
    $Binary = ".build/sketches_system-tests_06_ha-lamp-tcs-verification/06_ha-lamp-tcs-verification.ino.bin"
    & $ArduinoOta -address $DeviceIp -port 65280 -username arduino -password $OtaPassword -sketch $Binary -upload /sketch -b

Keep Serial Monitor closed during OTA upload.

## Safety notes

- Keep the combined 3.3 V rail within the documented power budget.
- Do not connect the 20 mA IR LED directly to D3.
- Keep the TCS34725 module LED off during lamp verification.
- This test does not switch mains hardware directly.

## Validation checklist

- Startup expected and actual states are UNKNOWN.
- 07:00 sends exactly one toggle and expected state changes to ON.
- A positive Clear jump produces LAMP_ON_VERIFIED and actual state ON.
- 15:00 sends exactly one toggle and expected state changes to OFF.
- A negative Clear jump produces LAMP_OFF_VERIFIED and actual state OFF.
- Serial Clear deltas comfortably exceed the calculated threshold.
- Ambient light changes do not cause verification without an IR event.
- Failed or missing TCS data leaves actual state UNKNOWN.
- Restart sends no IR command and resets both state sensors to UNKNOWN.
- MQTT reconnect republishes states without sending IR.
- Water and all TCS diagnostics continue updating.
- Daily alarms continue rearming across day boundaries.
- OTA remains reachable.
- Serial remains optional.
