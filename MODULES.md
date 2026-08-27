# MODULES.md – Firmware module design

This document describes the intended firmware modules for the Terrarium controller.

The goal is clear module boundaries. `AutoTerraController.ino` should coordinate modules but not contain hardware or business logic.

## 1. Module overview

```text
sketches/alpha/AutoTerraController/AutoTerraController.ino

Config.h / Config.cpp
Types.h
Debug.h
Credentials.h

RtcClock.h / RtcClock.cpp
TimeSync.h / TimeSync.cpp
Persistence.h / Persistence.cpp
ModeManager.h / ModeManager.cpp
FaultManager.h / FaultManager.cpp

IRMap.h / IRMap.cpp
IRControl.h / IRControl.cpp
Fade.h / Fade.cpp
LightRuntime.h / LightRuntime.cpp
LightSensorTcs34725.h / LightSensorTcs34725.cpp

Sht45Sensor.h / Sht45Sensor.cpp
WaterTempNtc.h / WaterTempNtc.cpp
LiquidSensor.h / LiquidSensor.cpp
FanControl.h / FanControl.cpp
PumpSafety.h / PumpSafety.cpp

WiFiManager.h / WiFiManager.cpp
HomeAssistantBridge.h / HomeAssistantBridge.cpp
```

## 2. `AutoTerraController.ino`

Responsibilities:

- initialize all modules,
- call `begin()` methods,
- call periodic `update()` methods,
- keep loop non-blocking,
- avoid hardware-specific logic.

`AutoTerraController.ino` shall not:

- directly parse Home Assistant commands,
- directly read sensors except for temporary diagnostics,
- directly manipulate EEPROM,
- directly contain fallback state machine logic.

## 3. `Config.*`

Responsibilities:

- pin assignments,
- default intervals,
- default fan curves,
- default light schedule,
- default pump behavior,
- compile-time options,
- non-secret constants.

Do not store WiFi or MQTT passwords here. Use `Credentials.h`.

## 4. `Types.h`

Responsibilities:

- shared enums,
- shared structs,
- small data transfer structures,
- persistent config and runtime structure declarations.

Expected types:

- `LightMode`
- `FanMode`
- `PresetId`
- `RgbwLevel`
- `LightPreset`
- `FanCurvePoint`
- `FanCurve`
- `PersistentConfig`
- `PersistentRuntime`
- `FaultFlags`
- `ModuleAvailability`

## 5. `Debug.h`

Responsibilities:

- provide debug macros,
- make debug compile-time controlled,
- never persist debug state,
- allow module-prefixed debug messages.

Suggested macros:

```cpp
DBG_PRINT(...)
DBG_PRINTLN(...)
DBG_PRINTF(...)
DBG_MODULE(moduleName, message)
```

Debug output is useful for development but cannot be required for normal operation.

## 6. `RtcClock.*`

Responsibilities:

- initialize DS3231,
- own DS3231 INT/SQW on D2,
- reserve and prepare DS3231 32kHz input on D8,
- read current time,
- configure two DS3231 alarms for stand-alone light mode,
- read and clear alarm flags,
- report RTC availability,
- detect invalid time if possible.

The RTC alarm line uses `INPUT_PULLUP`.

The DS3231 alarms are only for stand-alone mode.

The DS3231 32kHz input on D8 is optional and prepared only. `RtcClock` shall not attach a 32kHz interrupt in v1 and shall keep 32kHz handling optional.

## 7. `TimeSync.*`

Responsibilities:

- synchronize RTC from NTP once per day,
- convert NTP UTC to local civil time,
- apply summer/winter time rules automatically using the production timezone
  approach selected before firmware implementation,
- handle manual sync request from Home Assistant,
- keep RAM time snapshots four times per day,
- provide fallback time from last timestamp plus uptime,
- expose last sync source and sync age.

Time source priority:

1. HA/NTP
2. DS3231 RTC
3. RAM timestamp + `millis()`
4. 8h on / 16h off timer fallback for light only

## 8. `Persistence.*`

Responsibilities:

- manage AT24C32 EEPROM using JC_EEPROM,
- read persistent blobs at boot,
- validate minimal headers,
- copy EEPROM data into RAM config/runtime,
- store the firmware-side RGBW table for User Presets 1-4 in the config blob,
- mark persistent configuration dirty on Home Assistant changes,
- batch dirty config writes to EEPROM after a 10 minute delay,
- do not require a manual save button for normal persistent configuration,
- avoid constant EEPROM reads during runtime.

Persistent storage model:

- Config blob
- Runtime blob

Header:

```text
magic
version
length
```

No CRC.

Runtime rule:

```text
RAM is the active source of truth.
EEPROM is only boot source and persistent backup.
```

## 9. `ModeManager.*`

Responsibilities:

- track active light mode,
- track active fan mode,
- detect HA timeout,
- switch to stand-alone fallback after 5 minutes,
- expose current fallback state,
- coordinate mode changes without duplicating module logic.

Important:

- light mode and fan mode are separate.
- fan manual mode remains active during HA loss.
- manual light commands are not persistent.

## 10. `FaultManager.*`

Responsibilities:

- collect faults from all modules,
- distinguish faults, warnings, and diagnostics,
- expose module availability,
- decide which local reactions are required,
- keep faults latched when appropriate,
- republish current fault state after HA reconnect.

FaultManager shall not hide hardware faults just because communication has recovered.

## 11. `IRMap.*`

Responsibilities:

- store IR address and command codes,
- store remote-button table,
- store factory preset command mapping,
- store User Preset 1-4 command mapping if applicable,
- store direct IR command mapping.

`IRMap` does not own the editable firmware-side RGBW table for User Presets 1-4. That configuration belongs to runtime configuration and persistent storage.

No timing or send logic belongs here.

## 12. `IRControl.*`

Responsibilities:

- initialize IR output,
- queue IR commands,
- send commands non-blockingly,
- enforce minimum command spacing,
- report buffer overflow.

D3 is currently assigned to the IR LED.

## 13. `Fade.*`

Responsibilities:

- compute local fade between RGBW states,
- use RGBW levels 0..10,
- treat RGBW `0,0,0,0` as dark, not as proof of Power OFF,
- accept already resolved RGBW targets, including User Presets resolved through the stored RGBW table,
- support resume from elapsed time,
- report fade progress and completion,
- replace the final decrement of an exact all-zero target with a controlled
  POWER command and retain the latent RGBW anchor,
- request IR commands through `IRControl`.

Fade does not decide why a fade starts. That belongs to LightRuntime or Schedule handling.

## 14. `LightRuntime.*`

Responsibilities:

- implement light modes,
- handle manual commands,
- handle stand-alone triggers,
- handle HA schedule triggers,
- resolve target presets into RGBW values,
- track lamp power certainty separately from the RGBW state model,
- resume a fade from controller-known OFF by toggling on and waiting only the
  normal IR command interval; TCS verification is diagnostic rather than a gate,
- ensure the lamp is powered on before sending commands that it ignores while
  Power is OFF,
- leave the current lamp state unchanged when production changes into
  STANDALONE; the next configured alarm takes control,
- preserve dynamic-program pause/resume semantics for manual START/PAUSE,
- use the persistent firmware-side RGBW table for User Presets 1-4,
- handle Home Assistant User Preset RGBW editor saves by updating RAM and requesting persistent storage,
- store fade recovery data,
- decide when to use fallback,
- interact with TCS34725 validation.

Manual command behavior:

- interrupts active fade,
- lasts until next scheduled trigger,
- is not persistent,
- may update TCS-verified actual power state but does not overwrite the
  schedule-owned expected power state.

HA schedule behavior:

- store start time, target preset, duration, start state, target state,
- resume or complete after restart if runtime data is available.

## 15. `LightSensorTcs34725.*`

Responsibilities:

- initialize TCS34725,
- own TCS34725 LED control on D4,
- initialize D4 as `OUTPUT` and set it LOW by default so the module LED is off,
- optionally use the LED later during controlled measurement modes,
- own TCS34725 INT on A7 using `INPUT_PULLUP` and a falling-edge interrupt because the INT output is active LOW and open-drain,
- keep the ISR limited to setting a flag; the Test 2 counter is not part of production behavior,
- read completed RGBC data in `update()` without calling the blocking `getRawData()`,
- clear the sensor interrupt after the direct register read,
- retain RGBC values internally for calculations and calibration,
- calculate normalized R/G/B channel shares,
- calculate approximate CIE 1931 x/y using the documented empirical RGB-to-XYZ correlation,
- calculate lux and correlated color temperature,
- expose derived diagnostics rather than raw RGBC channels to Home Assistant,
- perform on/off verification,
- provide current clear value for calibration,
- detect sensor availability.

Calibration values:

- off reference clear,
- minimum-on reference clear,
- global deviation threshold, initially 5%.

Events to measure:

- periodic checks,
- fade start,
- target preset reached,
- light mode change.

v1 uses the TCS34725 A7 data-ready interrupt to avoid blocking integration-time delays while retaining periodic and event-triggered publication behavior.

## 16. `Sht45Sensor.*`

Responsibilities:

- initialize SHT45,
- read air temperature and humidity,
- publish or provide values at regular intervals,
- report availability,
- expose measurement error state.

No hardware alert logic exists.

Data use:

- values are published to HA,
- values are used locally by FanControl in AUTO mode.

If SHT45 is unavailable:

- publish unavailable/fault,
- AUTO fan behavior must use a defined fallback,
- MANUAL fan mode remains manual unless later explicitly changed.

## 17. `WaterTempNtc.*`

Responsibilities:

- initialize thermistor reading,
- read analog input,
- convert using NTC_Thermistor,
- provide Celsius, Fahrenheit, Kelvin,
- detect implausible values if possible,
- report availability/fault.

A0 is the assigned analog input. Divider topology, resistor value, and analog wiring are documented in `HARDWARE.md`.

## 18. `LiquidSensor.*`

Responsibilities:

- count square-wave pulses from liquid sensor,
- classify sensor level,
- compute water height in mm,
- apply 6-hour stabilization rule for noncritical level decreases,
- immediately report without-liquid state,
- report fast drop warning,
- report sensor availability.

Normal publication:

- water level in mm.

Optional diagnostics during setup, calibration, or troubleshooting:

- level,
- raw frequency.

The normal user-facing Home Assistant value is water level in mm. Internal level and raw frequency are not required for the regular dashboard unless calibration or troubleshooting requires them.

PumpSafety consumes raw or classified level for safety decisions.

## 19. `FanControl.*`

Responsibilities:

- implement AUTO and MANUAL fan modes,
- store and apply manual fan percent,
- apply temperature and humidity fan curves,
- compute effective fan percent,
- convert effective percent to inverted PWM hardware duty,
- measure two tach inputs,
- compute RPM for each fan,
- diagnose RPM faults/mismatches,
- expose values to HomeAssistantBridge.

Persistent values:

- fan mode,
- manual percent,
- fan curves,
- minimum PWM,

Important:

- PWM is output on D6 through an inverting 2N3904 NPN transistor stage.
- D6 drives the transistor base through a 2.2 kΩ resistor; the shared fan PWM node is the transistor collector.
- The blue PWM wires of both fans share the collector node with an external 2.2 kΩ pull-up to +5 V.
- The 5 V fan PWM node must not be directly connected to a Nano GPIO.
- inversion handling belongs inside `FanControl`.
- tach pull-ups are separate external 10 kΩ resistors to 3.3 V, one per tach input.
- fan 1 tach uses D9 and fan 2 tach uses D10.
- tach signals must not be tied together and must not use 5 V pull-ups.
- RPM calculation should assume two pulses per revolution unless hardware testing proves otherwise.
- one RPM table will be provided later for both fans.

## 20. PumpSafety

Responsibilities:

- own the D11 nonblocking pulse engine: OFF 200 ms, ON 600 ms, idle LOW,
- track desired, reported actual, feedback availability, and active-button
  states separately,
- consume water-level safety state and enforce immediate/qualified cutoff,
- enforce 20-second lockout and no automatic restart,
- restore persistent normal ON only after a fresh safe measurement,
- keep sensor-failure maintenance override volatile,
- request fresh HA feedback without depending on retained state,
- correct reported ON only during enforced safety and cap corrections at 20,
- warn without blind retry when feedback is missing,
- force OFF before OTA while preserving MQTT/OTA servicing outside the short
  protocol pulse.

PumpSafety depends on a small smart-switch feedback adapter, but all water
cutoff decisions remain local. At safe water, external switch changes only
update actual state.

Persistent value:

- normal pump maintenance desired state.

Nonpersistent values include actual feedback, availability, lockout timing,
correction episode, and sensor-failure override.
## 21. `WiFiManager.*`

Responsibilities:

- connect to WiFi using WiFiNINA,
- reconnect as needed,
- expose WiFi state,
- avoid storing secrets in source files other than `Credentials.h`.

## 22. `HomeAssistantBridge.*`

Responsibilities:

- create ArduinoHA device,
- define all HA entities,
- define User Preset RGBW editor entities,
- publish values,
- receive commands,
- translate HA commands into module calls,
- translate User Preset RGBW editor actions into `LightRuntime` calls,
- publish availability,
- republish state after reconnect.

No custom MQTT payload architecture is planned for v1.

A previous test confirmed that a sensor entity can publish text-like status values in the chosen Home Assistant setup.

## 23. Update timing overview

Suggested starting intervals:

| Module | Interval / trigger |
|---|---|
| SHT45 | measure ~30 s, publish >=60 s |
| NTC | ~60 s |
| LiquidSensor | ~60 s |
| TCS34725 | periodic + light events |
| Fan RPM | frequent enough for stable RPM, design later |
| HA publish | on change + periodic heartbeat |
| RTC/NTP sync | daily + manual button |
| RAM time snapshot | four times daily |
| EEPROM write | only on changes |
