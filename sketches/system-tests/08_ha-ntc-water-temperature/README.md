# HA NTC water temperature integration

## Purpose

This is staged Home Assistant integration Test 8. It retains the complete,
validated Test 7 revision `7r3` behavior and adds the B3950 10K NTC water
temperature sensor on A0.

The sketch publishes Celsius, Fahrenheit, Kelvin, a fault entity, and a
text-like diagnostic status. NTC faults do not block WiFi, MQTT, OTA, RTC,
I2C recovery, lamp control, or the other sensors.

## Credentials

Copy the validated local Test 7 credentials into this sketch folder:

    Copy-Item sketches/system-tests/07_ha-sht45-integration/Credentials.h sketches/system-tests/08_ha-ntc-water-temperature/Credentials.h

`Credentials.h` remains ignored by Git. No new fields are required.

## Wiring

All Test 7 wiring remains unchanged. Add the validated NTC divider:

    Nano 3V3
      -> 8.2 kOhm fixed resistor
      -> A0
      -> B3950 10K NTC
      -> GND

- A0 is the analog measurement node.
- The fixed 8.2 kOhm resistor is the permanently installed upper divider leg.
- The NTC is the lower divider leg.
- AREF remains disconnected.
- Keep the Nano and exposed wiring dry while handling the water probe.

## Runtime behavior

The sketch explicitly uses 10-bit ADC resolution because
`NTC_Thermistor` 1.1.4 assumes a maximum reading of 1023.

One measurement runs immediately after boot and then every 60 seconds. Each
measurement consists of:

- 20 normal raw ADC samples with 250 microseconds between samples
- one `NTC_Thermistor` Kelvin reading using 10 samples and 5 ms spacing
- Celsius and Fahrenheit derived from that same Kelvin result

The approximately 65 ms synchronous measurement occurs only once per minute.
All longer scheduling, retries, MQTT, RTC, sensor acquisition, and OTA behavior
remain non-blocking.

Numeric entities expire after 150 seconds. A failed measurement sets the fault
entity and status immediately but does not republish stale temperatures, so
Home Assistant changes the numeric values to unavailable.

## Fault detection

| Status | Meaning |
|---|---|
| `STARTING` | No completed NTC measurement yet |
| `OK` | ADC and converted temperature are plausible |
| `SHORT_TO_GND_OR_OPEN_UPPER` | Averaged ADC is within 5 counts of zero |
| `OPEN_NTC_OR_SHORT_TO_3V3` | Averaged ADC is within 5 counts of 1023 |
| `CONVERSION_ERROR` | Library result is not finite or not positive |
| `IMPLAUSIBLE_TEMPERATURE` | Converted temperature is outside -20 to 80 deg C |

The plausibility range is a fault-detection guard for this test, not a
terrarium warning threshold.

The open-NTC diagnosis assumes the documented fixed 8.2 kOhm upper resistor is
permanently installed. If both divider legs are removed, A0 floats and the Nano
cannot reliably distinguish the resulting arbitrary ADC value from a valid
measurement.

## Home Assistant entities

| Object ID | Meaning |
|---|---|
| `terrarium_water_temperature_c` | Water temperature in degrees Celsius |
| `terrarium_water_temperature_f` | Water temperature in degrees Fahrenheit |
| `terrarium_water_temperature_k` | Water temperature in Kelvin |
| `terrarium_water_temp_fault` | ON when the NTC input or conversion is invalid |
| `terrarium_water_temp_status` | Text-like diagnostic state |

All entities from Test 7 remain present. Test 8 registers 27 ArduinoHA entities,
so the `HAMqtt` constructor explicitly receives a capacity of 27 instead of
using the library default of 24.

## Expected Serial output

Serial remains optional and is never required for boot. A successful line is
similar to:

    NTC,status=OK,raw_adc=538.4,temperature_c=27.1,temperature_f=80.8,temperature_k=300.2

A disconnected NTC is similar to:

    NTC,status=OPEN_NTC_OR_SHORT_TO_3V3,raw_adc=1023.0,temperature=unavailable

The periodic status line additionally contains `ntc_fault` and `ntc_status`.

## Compile and OTA upload

Compile Test 8:

    $env:SKETCH = "sketches/system-tests/08_ha-ntc-water-temperature"
    .\scripts\check-arduino.ps1

Find the uploader in the Arduino SAMD core:

    Get-ChildItem "$env:LOCALAPPDATA\Arduino15" -Recurse -Filter arduinoOTA.exe

With the shared AutoTerra toolchain, also check:

    Get-ChildItem $env:AUTOTERRA_ARDUINO_HOME -Recurse -Filter arduinoOTA.exe

Upload the compiled binary:

    & "<path-to-arduinoOTA.exe>" -address <ota-host-or-ip> -port 65280 -username arduino -password "<ota-password>" -sketch ".build\sketches_system-tests_08_ha-ntc-water-temperature\08_ha-ntc-water-temperature.ino.bin" -upload /sketch -b

Use the OTA hostname from `Credentials.h`, or the Nano IP address if hostname
resolution is unavailable.

Version 8r3 explicitly allocates all 27 ArduinoHA entity slots. NTC open-circuit
detection relies on the permanently installed 8.2 kOhm upper divider resistor.

## Validation checklist

- Home Assistant discovers all five NTC entities; Kelvin, fault, and status are
  present beyond the former 24-entity boundary.
- Keep the fixed 8.2 kOhm upper divider resistor installed for all NTC tests.
- Normal measurement reports fault OFF and status `OK`.
- Celsius is plausible and agrees with the standalone NTC test.
- Fahrenheit and Kelvin describe the same measurement as Celsius.
- Warming the NTC increases the reported temperature and lowers raw ADC.
- Disconnecting the NTC produces `OPEN_NTC_OR_SHORT_TO_3V3`.
- Numeric temperatures become unavailable within 150 seconds of a fault.
- Reconnecting the NTC clears the fault on the next 60-second measurement.
- MQTT reconnect republishes current NTC state and valid values.
- Test 7 I2C recovery, RTC alarms, lamp verification, water level, SHT45, TCS,
  MQTT, and OTA behavior remain operational.
- OTA upload succeeds without Serial attached.
