# System Test 12r9: Smart-switch button and load diagnostics

Sketch identity: **12_ha-pump-safety.ino - 12r9**

This test replaces the held D11 relay output with deterministic pushbutton
pulses for the pump smart switch: OFF is HIGH for 200 ms, ON is HIGH for
600 ms, and idle is LOW. The relay contacts connect only to the isolated local
button input. The smart switch carries the 230 V pump load.

NTC samples and fan tach pulses are discarded from the beginning of a button
pulse until three seconds after its release or the latest real feedback
transition. Their status is PUMP_SWITCH_BLANKING during that interval, and fresh
water-temperature and zero-RPM values are force-published when it ends. The
remaining sensors continue normally.

Revision 12r9 keeps the 12r8 pulse isolation and rate-limited, non-forced event
state reconciliation. While D11 is HIGH, the loop services only pulse timing and
the watchdog; network, I2C, sensor, and state-publish work resumes immediately
after the maximum 600 ms pulse. Discovery metadata now uses permanent storage,
Celsius units use the HA-compatible degree symbol, and legacy discovery cleanup
runs one topic at a time after boot. Pump Test Command records only manual command
targets; feedback and the automatic latency sequence no longer change it. A
successful ArduinoOTA apply is now reported as `BOOT_FIRMWARE_UPDATE` instead of
the generic `BOOT_SYSTEM_RESET`.

This is a diagnostic sketch. It does not implement production PumpSafety.

## Safety and wiring

The existing 0.1 uF + 100 ohm mains-rated RC snubber remains at the pump/load
side. Mains wiring must be enclosed, strain relieved, and touch safe. D6 remains
effectively 0 percent, D3 and D4 stay LOW, and D11 starts LOW.

OTA start and OTA apply send a synchronous OFF pulse before flashing. An OTA
connection which later fails authentication can therefore still switch OFF.

## Home Assistant

The existing **AutoTerra HA Test** device registers exactly 57 entities.

Pump-specific controls and diagnostics:

- Pump Test Command requests the appropriate manual pulse and retains the last accepted manual target. Feedback and latency-test transitions do not operate or mirror this switch.
- Pump Connected is operator context only and never changes D11.
- Pump Smart Switch Feedback is the actual state mirrored by HA.
- Pump Latency Test starts ten ON/OFF pairs.
- Pump Button Active is true only while D11 is physically HIGH.
- Feedback request sequence, last/max latency, sample count, timeout count, and
  latency-test progress support timing analysis.
- Existing relay-event, I2C, network, reset, sensor, and tach diagnostics remain.

A feedback value is fresh for a command only after that command increments Pump
Feedback Request Sequence. A retained value cannot complete a pulse. Manual
changes to the feedback entity are indistinguishable from the automation and
therefore count as explicit test injection.

## Required HA automation

Create a queued automation with these triggers:

1. State change of the real pump smart-switch entity.
2. State change of Pump Feedback Request Sequence.
3. Home Assistant start.

For trigger 2 and 3, wait five seconds. Then set Pump Smart Switch Feedback ON
when the real smart switch is ON, otherwise set it OFF. The request trigger is
required even if the real switch state did not change. Firmware waits seven
seconds before reporting FEEDBACK_TIMEOUT.

## Automatic latency test

The sequence establishes OFF if feedback is unknown or ON, then performs ten
ON/OFF pairs. If feedback is initially unknown, the deterministic OFF pulse is
accepted when D11 is released because an already OFF smart switch cannot
produce a state transition. This normalization is not a latency sample and still
completes the settling and diagnostic window. Every measured ON/OFF transition
requires matching fresh feedback. No automatic retry is used because retries
would invalidate the sample.

After matching feedback, the next opposite command waits for both at least
20 seconds of pump settling and completion of the 30-second subsystem
observation. The effective interval is normally about 30 seconds and never
below 20 seconds. It ends OFF. Manual OFF, MQTT loss, OTA, or feedback timeout
aborts it and requests OFF. Manual ON is rejected while it runs.

Important status values:

- ON_PULSE_ACTIVE / OFF_PULSE_ACTIVE: D11 is HIGH.
- WAITING_FOR_FRESH_FEEDBACK: pulse ended and HA confirmation is pending.
- LATENCY_NORMALIZATION_OFF_ACCEPTED: initial OFF normalization completed without a latency sample.
- LATENCY_NORMALIZATION_OFF_CONFIRMED: normalization received matching feedback but still did not count as a sample.
- PUMP_SWITCH_BLANKING: NTC and fan RPM are intentionally unavailable for the three-second interference window.
- FEEDBACK_MATCHED_DURING_PULSE: fresh matching feedback arrived before D11 returned LOW.
- FEEDBACK_MISMATCH_DURING_PULSE: a later fresh value during the same pulse invalidated an earlier match.
- FEEDBACK_MATCHED_SETTLING: confirmation arrived; observation continues.
- FEEDBACK_MISMATCH_WAITING: fresh feedback has the opposite state.
- FEEDBACK_TIMEOUT: no matching feedback arrived within seven seconds.
- LATENCY_TEST_COMPLETE: ten pairs completed and final state is OFF.
- LATENCY_ABORTED_*: sequence ended early; suffix gives the reason.
- EVENT_COMPLETE_OK / EVENT_COMPLETE_WITH_ERRORS: 30-second diagnostics ended.
- EVENT_UNPERSISTED: AT24C32 marker at address 0x0200 could not be written.
- OTA_FORCED_OFF: OTA safety pulse was sent.

## Build and OTA

Build:

    $env:SKETCH = "sketches/system-tests/12_ha-pump-safety"
    .\scripts\check-arduino.ps1

Binary:

    .build\sketches_system-tests_12_ha-pump-safety\12_ha-pump-safety.ino.bin

Use the highest installed arduinoOTA.exe below
%LOCALAPPDATA%\Arduino15\packages\arduino\tools\arduinoOTA.

The installed `arduinoOTA.exe` 1.3.0 has a fixed timeout of about ten seconds.
It can report `Error flashing the sketch` while the Nano is still applying a
valid image. Wait up to 60 seconds, then verify reachability, Sketch Identity,
Reset Cause, Boot Count, and Uptime. `BOOT_FIRMWARE_UPDATE` confirms that the
ArduinoOTA image was applied; watchdog failures remain `BOOT_WATCHDOG_RESET`.

## Hardware validation

1. Measure idle LOW, 200 ms OFF, and 600 ms ON.
2. Validate feedback after a real change and an unchanged request.
3. Ten-pair runs with and without the former direct pump load are accepted as the completed interference-source diagnosis.
4. Verify at least 20 seconds between opposite pump states and the full 30-second observation window.
5. The energized load-connect/load-disconnect comparison is accepted from the completed interference-source diagnosis; verify the 60-second automatic OFF on the smart-switch setup.
6. Restart MQTT; reconnect must publish state without sending a pulse.
7. Verify OTA OFF and observe at least three hours for resets and errors.
8. Confirm that NTC and both RPM statuses show PUMP_SWITCH_BLANKING during each short switching window and recover with freshly published values.