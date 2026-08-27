# DECISIONS.md – AutoTerra design decisions

## Purpose

This document records important AutoTerra design decisions and the reasoning behind them.

It is not a commit changelog. It exists to help future contributors understand why the current design is shaped the way it is.

## Decision format

Decision entries use this structure:

Title line:
`## YYYY-MM-DD – Decision title`

Status:
`Accepted`

Decision:
A short description of the decision.

Reason:
Why this decision was made.

Consequences:
What this means for the project.

## Accepted decisions

## 2026-05-16 – Documentation-first workflow before firmware implementation

Status:
Accepted

Decision:
AutoTerra will complete and review the core documentation set before production firmware implementation starts.

Reason:
The controller combines hardware safety, persistence, Home Assistant integration, fallback behavior, and several sensors. Defining the intended behavior first reduces accidental implementation drift.

Consequences:
Firmware work must follow `SPEC.md`, `MODULES.md`, `entity-model.md`, `libraries.txt`, `HA_DASHBOARD.md`, `HA_AUTOMATIONS.md`, and `AGENTS.md`. Open work and validation tasks belong in `ROADMAP.md`.

## 2026-05-16 – Arduino Nano 33 IoT as the only target board

Status:
Accepted

Decision:
The only target board for v1 is Arduino Nano 33 IoT.

Reason:
The selected hardware, WiFi support, pin plan, and SAMD21 behavior are specific to this board.

Consequences:
No AVR, Arduino Mega, or generic compatibility layer should be added unless the decision is explicitly revisited.

## 2026-05-16 – SHT45 replaces SHT31; no hardware alert mode

Status:
Accepted

Decision:
AutoTerra uses the Sensirion SHT45 for air temperature and humidity, and does not use SHT31-style hardware alert mode.

Reason:
The selected SHT45 design does not provide the earlier SHT31 alert-register workflow.

Consequences:
Threshold evaluation and fault reporting belong in firmware logic, not hardware alert pins or SHT31 alert registers.

## 2026-05-16 – Home Assistant handles configuration and dashboards; Arduino keeps local hardware safety

Status:
Accepted

Decision:
Home Assistant is responsible for configuration, dashboards, notifications, and schedule triggers, while the Arduino remains responsible for local hardware safety and fallback behavior.

Reason:
The controller must remain safe when WiFi, MQTT, or Home Assistant is unavailable.

Consequences:
Pump cutoff, sensor reads, fan PWM generation, RPM measurement, IR output, local fades, and fallback logic must run locally on the Arduino.

## 2026-05-16 – No custom MQTT payload model for v1; use ArduinoHA entities

Status:
Accepted

Decision:
AutoTerra v1 will use ArduinoHA entities instead of a custom MQTT payload architecture.

Reason:
ArduinoHA provides Home Assistant discovery and entity abstractions that match the intended integration model.

Consequences:
Entity design belongs in `entity-model.md`. Fan curves and configuration values may use multiple standard entities rather than custom packed MQTT payloads.

## 2026-05-16 – Text-like status output via sensor entity is accepted

Status:
Accepted

Decision:
Text-like status output through a sensor entity is accepted for v1.

Reason:
A separate proof-of-concept test confirmed that this works in the selected Home Assistant setup.

Consequences:
The firmware may expose system status text through an ArduinoHA sensor entity, and this premise should be preserved in documentation.

## 2026-05-16 – AT24C32 EEPROM is persistent storage; RAM is runtime source of truth

Status:
Accepted

Decision:
The AT24C32 EEPROM stores persistent configuration and recovery data, but RAM is the active source of truth after boot.

Reason:
Constant EEPROM reads are unnecessary and would make runtime behavior more fragile and slower. EEPROM reads do not cause wear, but repeated runtime reads add I2C traffic, expose the firmware to avoidable bus-failure paths, and blur the rule that RAM is the active source of truth after boot.

Consequences:
The firmware reads EEPROM at boot, copies valid data into RAM, and updates RAM immediately on changes. Normal persistent configuration changes mark the config dirty and are batched into an EEPROM write after 10 minutes without a manual save button. Runtime recovery data may use separate write timing when delayed persistence would reduce recovery correctness.

## 2026-05-16 – EEPROM validation uses magic, version, and length, but no CRC

Status:
Accepted

Decision:
EEPROM blobs use minimal validation fields: `magic`, `version`, and `length`. CRC is not used for v1.

Reason:
A CRC stored in the same EEPROM can itself be corrupted, and the extra complexity is not justified for the first version.

Consequences:
The firmware should reject obviously incompatible blobs but should not implement CRC validation unless this decision is revisited.

## 2026-05-16 – Persistent storage uses a config blob and a runtime blob

Status:
Accepted

Decision:
Persistent storage is split into a configuration blob and a runtime recovery blob.

Reason:
Long-lived user configuration and short-lived recovery state have different lifecycles and should not be conflated.

Consequences:
Persistence code must keep configuration values separate from fade recovery, time snapshots, and other runtime recovery data.

## 2026-05-16 – Fan control supports AUTO and MANUAL modes with persistent manual settings

Status:
Accepted

Decision:
Fan control supports AUTO and MANUAL modes. Fan mode and manual fan percent are persistent.

Reason:
Manual fan control must remain predictable during Home Assistant or MQTT loss.

Consequences:
The firmware must retain manual fan mode and the last manual percent across restart and communication loss.

## 2026-05-16 – Fan PWM uses an inverting 2N3904 driver and effective fan percent

Status:
Accepted

Decision:
Internal fan logic uses effective fan percent, while `FanControl` converts that value to the inverted PWM duty required by the external driver circuit. The shared fan PWM signal is driven through an inverting 2N3904 NPN transistor stage. The shared fan PWM node uses a 2.2 kΩ pull-up to +5 V, and the Nano GPIO must not directly drive the two fan PWM inputs. Fan tach pull-ups are separate 10 kΩ resistors to 3.3 V.

Reason:
The transistor stage protects the Nano GPIO from the 5 V fan PWM line, supports both fan PWM inputs from one shared signal, and keeps inversion isolated at the hardware boundary.

Consequences:
`FanControl` owns the conversion from effective fan percent to inverted PWM hardware duty. Tach inputs remain separate and use 3.3 V pull-ups to protect Nano inputs.

## 2026-05-25 – Use analogWrite-based fan PWM for v1

Status:
Accepted

Decision:
AutoTerra v1 uses Arduino `analogWrite()`-based fan PWM on D6 through the inverting 2N3904 driver.

Reason:
`analogWrite()`-based PWM worked reliably with the inverting 2N3904 driver, and both fan tach inputs worked. Manual hardware tests measured minimum startup and minimum stable running values. A/B testing showed no audible difference between `analogWrite()` and approximately 25 kHz PWM. The approximately 25 kHz mode requires taking ownership of TCC0 on the Nano 33 IoT, changes the PWM-to-RPM response, and would require separate calibration.

Consequences:
The v1 fan calibration table is based on `analogWrite()` results. Custom approximately 25 kHz fan PWM remains a future option. If approximately 25 kHz PWM is enabled later, the fan calibration table must be repeated or confirmed. TCC0 ownership and IR regression testing remain relevant only if approximately 25 kHz PWM is adopted later.

## 2026-05-16 – SHT/I²C errors do not automatically force MANUAL fan mode to 100%

Status:
Accepted

Decision:
SHT or I²C errors are reported, but they do not automatically override MANUAL fan mode to 100%.

Reason:
Manual fan mode is an intentional user-controlled state and should not be unexpectedly replaced by fault behavior unless requirements change.

Consequences:
Faults must be visible in Home Assistant, but MANUAL fan mode remains manual during these errors.

## 2026-05-16 - Pump cutoff has a 20 s lockout; maintenance override is not persistent

Status:
Accepted

Decision:
Pump cutoff is enforced locally and remains active for at least 20 s after a critical water level. The maintenance config (MC) request is persistent only for the normal safe ON state, but Home Assistant may only restore it to actual relay output after a fresh valid noncritical water level check. After the lockout, Home Assistant may consciously re-enable or disable the pump for maintenance/diagnostics regardless of the measured water level, but that override is not persistent.

Reason:
Pump safety must not depend on network availability. The user should not have to re-enable the pump after every ordinary controller restart when water level is safe, but maintenance override should require conscious confirmation after every restart and after every cutoff lockout.

Consequences:
The firmware must not auto-restart the pump after cutoff, must reject pump maintenance enable commands during the 20 s lockout, and must clear maintenance override on Arduino restart. Because the pump area can refill after suction stops, an apparent recovered level after cutoff is not enough to restart the relay automatically.

## 2026-05-16 – Water level downward changes use 6-hour stabilization except without liquid

Status:
Accepted

Decision:
Official downward changes between noncritical water levels require a 6-hour stabilization period, while `without liquid` triggers immediate pump cutoff.

Reason:
Normal water movement may cause transient lower readings, but no-liquid state is safety-critical.

Consequences:
`LiquidSensor` must track candidate lower levels over time and `PumpSafety` must react immediately to `without liquid`.

## 2026-05-16 – Light fallback without valid time uses 8 h User Preset 2 and 16 h off

Status:
Accepted

Decision:
If no valid time source is available beyond the allowed fallback period, light control uses an 8-hour on / 16-hour off timer with User Preset 2.

Reason:
The terrarium should retain a simple, predictable light cycle even without RTC, NTP, or Home Assistant time.

Consequences:
This minimal timer fallback applies to light behavior only and does not replace other safety logic.

## 2026-05-25 – Firmware keeps an editable RGBW model for lamp User Presets

Status:
Accepted

Decision:
Home Assistant edits and persists the firmware-side RGBW model for User Presets 1-4. This model is separate from the lamp-internal preset memory.

Reason:
The Arduino needs RGBW values for local fades, schedules, status, and recovery, but the lamp-internal User Presets can only be stored through the original remote-control workflow.

Consequences:
Changing a User Preset on the real lamp requires updating the matching RGBW model in Home Assistant as well. The firmware stores the RGBW model in EEPROM and uses it for fade and schedule calculations.

## 2026-05-16 – TCS34725 v1 uses global Clear-channel on/off validation only

Status:
Accepted

Decision:
The first TCS34725 implementation uses the Clear raw channel for broad light on/off validation, not full color validation.

Reason:
Room daylight and ceiling light may make full validation unreliable, and the first version only needs a broad expected/actual mismatch check.

Consequences:
Firmware should publish warnings for mismatches, but full RGB/lux/color-temperature validation is deferred.

## 2026-05-16 – Credentials example is deferred until first WiFi/MQTT implementation

Status:
Accepted

Decision:
`Credentials.example.h` will be created with the first WiFi/MQTT implementation, not during documentation-only setup.

Reason:
The exact credential structure should follow the actual WiFi and MQTT implementation interfaces. Until connectivity code exists, credential fields should not be guessed.

Consequences:
Documentation may mention the planned credentials example, but this documentation-only phase does not need to create it yet. The file should contain only credentials that are actually needed by the implemented connectivity layer.

## 2026-05-17 – Optional TCS34725 and DS3231 signal lines are wired and reserved from the start

Status:
Accepted

Decision:
Optional TCS34725 LED/INT and DS3231 32kHz lines are wired and reserved from the start. D4 is TCS34725 LED control with LOW = LED off and HIGH = LED on. D7 is TCS34725 INT prepared input with `INPUT_PULLUP` because INT is open-drain. D8 is DS3231 32kHz prepared input with `INPUT_PULLUP`.

Reason:
Wiring optional signals from the start avoids later rewiring if these functions become useful during calibration, diagnostics, or future firmware versions.

Consequences:
These functions may be initialized safely even when not actively used in v1. TCS34725 INT and DS3231 32kHz remain optional prepared inputs; v1 does not depend on them.

## 2026-06-01 – Liquid level sensor frequency input uses A1, not D5

Status:
Accepted

Decision:
The CQRobot multi-point liquid level sensor frequency output uses A1 with `INPUT_PULLUP` and interrupt-based pulse counting. D5 is not used for this sensor.

Reason:
The original D5 assignment was based on a ChatGPT recommendation during early pin planning. Hardware test work showed that D5 is not suitable for the required external interrupt-based frequency input on the Arduino Nano 33 IoT, while A1 works for this test case.

Consequences:
The project pin map, hardware wiring documentation, and liquid sensor hardware test use A1 for the water level frequency input. Production `LiquidSensor` implementation must use A1 unless this decision is deliberately revisited.

## 2026-06-20 – TCS34725 INT moves from D7 to A7

Status:
Accepted

Decision:
TCS34725 INT uses A7 with `INPUT_PULLUP` and a falling-edge interrupt. The ISR only sets a flag. Test 2 additionally keeps a diagnostic counter, but later tests and production do not. The main loop reads completed RGBC values directly, without the delay in `getRawData()`, and then clears the sensor interrupt.

Reason:
The official Arduino SAMD 1.8.14 Nano 33 IoT variant marks D7 as `EXTERNAL_INT_NONE`, so `attachInterrupt()` silently rejects it. In this core, `digitalPinToInterrupt(P)` is only the identity `(P)`; the real capability check uses `g_APinDescription[pin].ulExtInt`. A7 is otherwise unused by AutoTerra and maps to `EXTERNAL_INT_3`. This also matches the Adafruit TCS34725 interrupt example, which uses the active-LOW data-ready signal to avoid waiting another integration period after reading.

Consequences:
The TCS34725 INT wire moves from D7 to A7. D7 is released. Pin maps, hardware wiring, module responsibilities, and combined HA tests use A7. Every completed integration may be consumed locally while Home Assistant and Serial publication remain rate-limited.

## 2026-06-20 – NTP uses an IANA timezone with automatic DST rules

Status: Superseded by the Test 4 fixed-offset decision below

Decision:

Deployment credentials provide an NTP server and an IANA timezone name. NTP UTC
is converted to local RTC time by firmware. Fixed UTC offsets and manual
summer/winter flags are not credential fields.

Reason:

NTP does not provide local civil time. A fixed offset would make the 07:00 and
15:00 DS3231 alarms wrong across daylight-saving transitions. Keeping the zone
name in deployment configuration identifies the intended local clock while the
transition rules remain testable firmware behavior.

Consequences:

The staged Test 4 implementation supports Europe/Vienna and applies CET/CEST at
01:00 UTC on the last Sunday in March and October. Unsupported zone names fail
explicitly instead of silently programming alarms with an incorrect offset.
Production TimeSync may extend the zone implementation without changing the
credential shape.

## 2026-06-20 – Home Assistant receives derived TCS color diagnostics

Status: Accepted

Decision:

TCS34725 RGBC channel values remain internal. Home Assistant receives normalized
R/G/B channel shares, approximate CIE 1931 x/y, correlated color temperature,
and lux. Raw RGBC entities are limited to the retained Test 2 diagnostic sketch.

Reason:

Raw channel counts depend on integration time, gain, sensor response, and light
level, so they are awkward to compare in Home Assistant. Normalized shares and
chromaticity are more useful for observing color composition while CCT and lux
retain familiar lighting information.

Consequences:

The CIE coordinates are explicitly approximate because they use the same
empirical RGB-to-XYZ correlation as the Adafruit helper rather than a
device-specific calibration. Delta-E and Duv remain deferred until the measured
chromaticity has been validated and a reference-light calibration workflow
exists.
## Superseded decisions

The D7 portion of the 2026-05-17 optional-signal decision is superseded by the 2026-06-20 A7 TCS34725 interrupt decision. D4 LED control and D8 DS3231 32kHz preparation remain unchanged.

## 2026-06-21 – Test 4 uses fixed Central European summer time

Status: Accepted

Decision:

The staged Test 4 credentials contain only the NTP server. The test converts
NTP UTC to fixed UTC+02:00 before setting the DS3231 and its 07:00 / 15:00
alarms. It does not evaluate summer/winter transitions.

Reason:

The reviewed Arduino timezone libraries either do not support the Nano 33 IoT
with Arduino SAMD 1.8.14, require explicit transition rules, depend on an
external timezone service, or do not provide a maintained offline IANA database
for this board. Timezone accuracy is not central to validating the staged alarm
and OTA flow.

Consequences:

Test 4 is one hour fast during Central European winter time. No timezone or
offset is exposed as a credential. Production firmware still requires an
automatic local-time solution; its data source and representation are deferred
and must be selected before TimeSync implementation.

## 2026-06-21 - RTC availability uses checked I2C reads

Status: Accepted

Decision:

RTC availability is determined by successful, validated DS3231 register reads.
`lostPower()` is used only to decide whether a reachable RTC contains valid time.
The optional 32kHz output on D8 is not used as a heartbeat and no interrupt is
attached to it in v1.

Reason:

A 32kHz signal can show oscillator activity but cannot prove that I2C
communication works or that the returned date/time bytes are valid. Polling it
would also add continuous edge-processing work without detecting the failure
mode observed during live I2C disconnect tests.

Consequences:

A failed checked read marks RTC entities unavailable, prevents publishing a
fabricated `00:00`, invalidates alarm state, and triggers later reinitialization,
NTP synchronization, and alarm scheduling. D8 remains reserved for optional
diagnostics.

## 2026-06-28 - Lamp Power OFF and RGBW zero are separate states

Status: Accepted

Decision:

The firmware tracks lamp power certainty separately from its internal RGBW
model. Power OFF is not represented by RGBW `0,0,0,0`.

Reason:

Test 13 showed that the PT2413 ignores all tested commands except SUN while
powered off. At RGBW `0,0,0,0`, it is visually dark but still accepts commands;
a power toggle from that state sets all four channels to step 10. Treating both
states as one would make scheduled fades and recovery send commands that the
lamp can ignore or would reconstruct the wrong channel state.

Consequences:

LightRuntime must ensure power is on before sending ordinary preset or relative
channel commands to a lamp known to be off. Fade calculations may use RGBW zero
without marking the lamp powered off. Unknown power after restart is resolved by
a directed action or TCS brightness-direction verification where possible.

## 2026-07-04 - Signal-present UNKNOWN uses a bounded pump grace period

Status: Accepted

Decision:

When the water sensor still produces a nonzero frequency but the current 2 s
window matches no calibrated level, normal pump operation retains an existing
noncritical confirmation for at most three measurement windows. `NO_LIQUID`
and complete signal loss still stop normal pump operation immediately. Cutoff
clears only after a valid noncritical measurement.

Reason:

A measurement window spanning a real Level 2 to Level 1 transition can fall
between both tolerance bands. Treating that transient `UNKNOWN` as dry water
feedback opened the relay, changed the local pump-compartment level, and could
repeat the transition. A bounded grace avoids relay chatter without allowing an
invalid nonzero signal to be trusted indefinitely.

Consequences:

Boot-time `UNKNOWN` never starts the pump because there is no prior confirmation
to retain. Persistent unclassified frequency becomes a sensor fault after about
6 s. The immediate no-liquid cutoff, 20 s lockout, and no-auto-restart rule are
unchanged.

## 2026-07-04 - Exact all-zero fades use a terminal power toggle

Status: Accepted

Decision:

For a fade whose exact target is RGBW `0,0,0,0`, the final relative decrement is
replaced by POWER while one channel remains at step 1. The controller records
Power OFF and retains that one-step value as the latent RGBW model. A later
nonzero fade toggles on and resumes after the normal 200 ms IR interval.

Reason:

At physical RGBW zero, POWER sets all channels to 10 instead of switching the
lamp off. Hardware validation confirmed that toggling from a nonzero final step
switches off and a later toggle restores the retained color value. TCS cannot
reliably detect every low-level transition under ambient light.

Consequences:

The controller-owned power state drives fade sequencing. TCS remains an
opportunistic Actual-state diagnostic and cannot block or abort these toggles.
Expected state remains schedule-owned. A powered-on lamp already at exact RGBW
zero cannot use this path without first establishing a nonzero anchor.

## 2026-07-04 - Test 15 separates schedule validation from recovery

Status: Accepted

Decision:

Test 15 validates persistent light modes, configurable stand-alone alarms,
Home Assistant triggers, and manual override without adding User Preset editing
or restart recovery. Static presets may fade, while dynamic presets are direct
IR schedule actions. Test 15 immediately reconciles the active stand-alone
interval on mode entry only to accelerate hardware validation.

Reason:

Mode and alarm behavior can be validated independently from EEPROM fade
recovery. Dynamic lamp programs do not expose a reliable terminal RGBW state,
so modeling them as local fades would create false state certainty.

Consequences:

Production mode entry leaves the current lamp state unchanged until the next
stand-alone alarm. Test 18 remains responsible for persistent User Preset RGBW
models, fade restart recovery, and time fallback. A schedule action is rejected
without IR when the state required by that target is unknown.

## 2026-08-27 - Pump uses smart-switch button pulses and actual-state feedback

The D11 relay no longer carries the pump mains load. Its potential-free contact
operates the local input of a smart switch. D11 is LOW at idle; 200 ms HIGH
requests OFF and 600 ms HIGH requests ON.

Home Assistant mirrors the smart switch's real output state. Every command
increments a request sequence so unchanged state is reasserted after five
seconds. Missing feedback warns without blind repetition. Automatic correction
is limited to enforced local safety, never ordinary safe-water operation, and
is bounded to 20 OFF retries per safety episode.

System Test 12r8 validates pulses, latency, load context, and EMI. System Test
21r1 validates PumpSafety. Tests 13-16 and 19 remain pump-passive until the new
actuator abstraction is accepted.

The smart switch may retain ON through Arduino power loss. This is an explicit
architecture limitation requiring final hardware acceptance or mitigation.
Test firmware sends an early boot OFF pulse; production must first reconcile
actual feedback, EEPROM desired state, and fresh water safety.