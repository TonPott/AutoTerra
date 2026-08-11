# HA RTC alarm IR toggle

## Purpose

This is staged Home Assistant integration Test 5. It retains the validated
WiFi, MQTT, ArduinoOTA, uptime, water-level, TCS34725, NTP, DS3231, and daily
alarm behavior from Test 4. It adds the lamp's single NEC toggle command:

- address: 0x04,
- command: 0x40,
- repeats: 0,
- 07:00 alarm: send toggle and publish expected state ON,
- 15:00 alarm: send toggle and publish expected state OFF.

The lamp has only one ON/OFF toggle command. Test 5 therefore publishes the
state expected from the schedule, not a verified physical lamp state. Test 6
will add TCS-based verification.

## Credentials

Copy the validated local Test 4 credentials into this sketch folder:

    Copy-Item sketches/system-tests/04_ha-ntp-rtc-alarms/Credentials.h sketches/system-tests/05_ha-rtc-ir-toggle/Credentials.h

Credentials.h remains ignored by Git. No new credential fields are required.

## Wiring

All Test 4 wiring remains unchanged. Add the separate 2N3904 IR driver described
in HARDWARE.md:

    Nano 3V3
      -> 120 ohm series resistor
      -> 940 nm IR LED anode
    IR LED cathode
      -> separate 2N3904 collector
    2N3904 emitter
      -> common GND
    D3
      -> 2.2 kohm resistor
      -> 2N3904 base
    optional 10 kohm resistor
      -> base to common GND

Do not connect the 20 mA LED directly to D3. Verify LED polarity and the
specific transistor lead order before applying power. Aim the LED directly at
the lamp's IR receiver for initial validation.

## IR behavior

D3 uses normal active-HIGH IRremote polarity with the external low-side driver.
The RTC interrupt handler only records the interrupt. The main loop then:

1. reads and clears DS3231 alarm flags,
2. queues one expected ON or OFF action,
3. rearms both daily alarms,
4. sends the queued NEC command through IRremote,
5. publishes the expected lamp state.

IRremote's NEC frame transmission is a short protocol-required synchronous
operation. There are no added delay calls or blocking retry loops; OTA, MQTT,
NTP, water, TCS, and RTC servicing resume immediately after the frame.

If both RTC alarm flags are found simultaneously, the sketch sends no toggle,
publishes expected state UNKNOWN, and reports IR_AMBIGUOUS_ALARMS. Sending a
toggle in that situation could not establish a trustworthy target state.

After restart, expected state is UNKNOWN because the controller cannot infer
the physical state of a toggle-only lamp. MQTT reconnect republishes the
current in-memory expected state.

## Home Assistant entity

| Object ID | Value |
|---|---|
| terrarium_light_expected_state | UNKNOWN, ON, or OFF |

The existing terrarium_rtc_test_status entity continues to report the alarm or
IR queue result. All Test 4 sensor entities remain available and continue their
normal publication intervals.

## Expected Serial output

At startup:

    AutoTerra hardware test 5: RTC alarms + IR lamp toggle
    IR,lamp_expected_state=UNKNOWN
    IRremote sender initialized on D3 with active-HIGH external driver.
    RTC,status=WAITING_FOR_ALARMS

At 07:00:

    RTC,status=Alarm 07:00
    IR,lamp_expected_state=ON
    IR,protocol=NEC,address=0x4,command=0x40,repeats=0,expected_state=ON

At 15:00:

    RTC,status=Alarm 15:00
    IR,lamp_expected_state=OFF
    IR,protocol=NEC,address=0x4,command=0x40,repeats=0,expected_state=OFF

Serial remains optional and boot never waits for it indefinitely.

## Compile command

A local Credentials.h is normally present for this combined test:

    $env:SKETCH = "sketches/system-tests/05_ha-rtc-ir-toggle"
    ./scripts/check-arduino.ps1

## OTA upload on Windows

Locate arduinoOTA.exe:

    $OtaRoots = @(
        "$env:LOCALAPPDATA/AutoTerra/arduino-cli/data/packages/arduino/tools/arduinoOTA",
        "$env:LOCALAPPDATA/Arduino15/packages/arduino/tools/arduinoOTA"
    ) | Where-Object { Test-Path -LiteralPath $_ }

    $ArduinoOta = $OtaRoots |
        ForEach-Object {
            Get-ChildItem -LiteralPath $_ -Recurse -Filter arduinoOTA.exe -ErrorAction SilentlyContinue
        } |
        Sort-Object LastWriteTime -Descending |
        Select-Object -First 1 -ExpandProperty FullName

Upload the compiled Test 5 binary:

    $DeviceIp = "192.168.1.123"
    $OtaPassword = "your-ota-password"
    $Binary = ".build/sketches_system-tests_05_ha-rtc-ir-toggle/05_ha-rtc-ir-toggle.ino.bin"
    & $ArduinoOta -address $DeviceIp -port 65280 -username arduino -password $OtaPassword -sketch $Binary -upload /sketch -b

Keep Serial Monitor closed during OTA upload.

## Safety notes

- Use the documented external transistor driver and common ground.
- Power the IR LED branch from Nano 3V3 and keep the documented shared-rail
  current budget in mind.
- Do not exceed the LED's 20 mA rating without a separate pulsed-current rating.
- This test controls only the low-voltage IR LED; it does not switch mains.

## Validation checklist before Test 6

- Startup expected state is UNKNOWN.
- 07:00 sends exactly one NEC toggle and HA changes expected state to ON.
- 15:00 sends exactly one NEC toggle and HA changes expected state to OFF.
- The physical lamp reacts once at each alarm.
- No unintended toggle occurs after restart or MQTT reconnect.
- MQTT reconnect republishes the current expected state without sending IR.
- Water and TCS values continue updating.
- Both RTC alarms continue rearming across day boundaries.
- OTA remains reachable before and after IR transmission.
- Serial remains optional.

## Hardware validation result

Test 5 passed on the Nano 33 IoT:

- Home Assistant initially reported expected state UNKNOWN.
- The 07:00 alarm changed expected state to ON and toggled the physical lamp on.
- The 15:00 alarm changed expected state to OFF and toggled the physical lamp
  off.
- Restarting the controller did not change the physical lamp state.
- Water and TCS values continued updating during IR operation.
- Both RTC alarms continued rearming across day boundaries.
- OTA remained reachable before and after IR transmission.
- Serial remained optional.

The MQTT reconnect path retained from Test 4 republishes state without queuing an
IR action. Test 5 is accepted as the base for Test 6 TCS lamp-state
verification.
