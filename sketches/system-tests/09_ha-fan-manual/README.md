# HA manual fan integration

## Purpose

Test 9 retains every validated Test 8 function and adds manual Home Assistant
control of the two Noctua NF-A4x20 5V PWM fans. Both fans share one effective
PWM command while their tachometer signals and faults remain separate.

AUTO control and EEPROM persistence are intentionally deferred to later tests.

## Wiring

All Test 8 wiring remains unchanged. Add the validated fan circuit:

Reuse the validated local `Credentials.h` from Test 8 or create an equivalent
ignored local file for this sketch. Never commit real credentials.

    D6 -> 2.2 kOhm -> 2N3904 base
    2N3904 emitter -> common GND
    2N3904 collector -> shared fan PWM node
    shared fan PWM node -> 2.2 kOhm -> +5 V
    both fan blue PWM wires -> shared fan PWM node
    both fan yellow wires -> +5 V
    both fan black wires -> common GND
    fan 1 green tach -> D9 with separate 10 kOhm pull-up to 3.3 V
    fan 2 green tach -> D10 with separate 10 kOhm pull-up to 3.3 V

The Nano 33 IoT SAMD variant maps D9 to `EXTERNAL_INT_4` and D10 to
`EXTERNAL_INT_5`. The sketch verifies these mappings before attaching falling
edge interrupts. Internal pull-ups are not enabled on either tach input.

## Safety

- Never connect the +5 V shared fan PWM node directly to a Nano GPIO.
- D6 drives only the transistor base through its 2.2 kOhm resistor.
- Tach pull-ups must connect to 3.3 V, never +5 V.
- Keep both tach outputs separate.
- Nano, fan supply, fan grounds, and transistor emitter require common GND.
- The fan supply must support both fans and their startup current.

## Runtime behavior

- Boot commands effective 0%, which becomes raw Arduino PWM 255 because the
  transistor stage is inverting.
- The Home Assistant fan entity controls ON/OFF and effective percentage.
- ON with no previous non-zero command uses 30%.
- A percentage command above zero turns the fans on at that percentage.
- OFF or 0% commands effective 0% and publishes 0 rpm for both fans.
- Tach pulses are counted in short ISRs and converted to RPM every 2 seconds,
  assuming two pulses per revolution.
- After a 5-second spin-up grace period, commanded motion below 100 RPM sets the
  corresponding fan fault only when that fan is above its reliable startup
  threshold. Fan 1 is expected from 7% upward, fan 2 from 9% upward.
- MQTT reconnect republishes fan state, effective PWM, RPM, and faults.
- OTA, MQTT, sensor scheduling, and RTC processing remain non-blocking.

## Home Assistant entities

Test 9 explicitly allocates 33 ArduinoHA entity slots: the 27 entities from
Test 8 plus these six entities:

| Object ID | Type | Meaning |
|---|---|---|
| `terrarium_fans` | Fan | Shared ON/OFF and effective percentage command |
| `terrarium_fan_pwm_percent` | Sensor | Effective fan output in percent |
| `terrarium_fan1_rpm` | Sensor | Fan 1 tach speed |
| `terrarium_fan2_rpm` | Sensor | Fan 2 tach speed |
| `terrarium_fan1_fault` | Binary sensor | Fan 1 below 100 RPM at 7% or higher |
| `terrarium_fan2_fault` | Binary sensor | Fan 2 below 100 RPM at 9% or higher |

RPM values stay valid at 0 rpm while the sketch is online; shared MQTT availability covers offline states.

## Expected Serial output

Serial remains optional. Representative output at 115200 baud:

    FAN,command=30%,arduino_pwm=179,state=ON
    FAN,effective=30%,fan1_rpm=1700.0,fan2_rpm=1780.0,fan1_fault=0,fan2_fault=0

## Compile and OTA upload

Compile Test 9:

    $env:SKETCH = "sketches/system-tests/09_ha-fan-manual"
    .\scripts\check-arduino.ps1

The resulting binary is under `.build\sketches_system-tests_09_ha-fan-manual\`.

Find the uploader in the Arduino SAMD core:

    Get-ChildItem "$env:LOCALAPPDATA\Arduino15" -Recurse -Filter arduinoOTA.exe

With the shared AutoTerra toolchain, also check:

    Get-ChildItem $env:AUTOTERRA_ARDUINO_HOME -Recurse -Filter arduinoOTA.exe

Upload the compiled binary:

    & "<path-to-arduinoOTA.exe>" -address <ota-host-or-ip> -port 65280 -username arduino -password "<ota-password>" -sketch ".build\sketches_system-tests_09_ha-fan-manual\09_ha-fan-manual.ino.bin" -upload /sketch -b

Use the OTA hostname from `Credentials.h`, or the Nano IP address if hostname
resolution is unavailable.

## Validation checklist

- Sketch boots and stays reachable with Serial detached.
- All 33 entities are discovered.
- Fans remain stopped after boot.
- HA ON starts both fans at 30% when no prior percentage was selected.
- HA percentage commands produce plausible RPM changes; below 7% for fan 1 and below 9% for fan 2, missing rotation is expected and not a fault.
- HA OFF stops both fans after spin-down.
- D9 and D10 report independent RPM values.
- Disconnecting one tach wire sets only that fan's fault after the grace period.
- Reconnecting the tach wire clears the fault on a later RPM update.
- MQTT restart restores current fan state, PWM, RPM, and fault values.
- OTA remains usable while both fans are running.
- All Test 8 sensors, RTC alarms, IR switching, and recovery behavior continue.
