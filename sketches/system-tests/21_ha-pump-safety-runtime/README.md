# System Test 21r1: Local pump safety with smart-switch feedback

Sketch identity: **21_ha-pump-safety-runtime.ino - 21r1**

Test 21 validates production PumpSafety against the new actuator. D11 drives the
isolated smart-switch button with 200 ms OFF and 600 ms ON pulses. The sketch
uses the existing **AutoTerra HA Test** device and exactly 54 ArduinoHA
entities. Robust sensor, I2C, network, OTA, EEPROM, watchdog, and tach
diagnostics come from Test 12r4.

## Boot and persistence

D11 starts LOW and an early OFF pulse is sent before network and I2C startup.
This is deliberate test behavior. The compatible config-v3 blob at AT24C32
address 0x0000 is read without changing fan or light fields.

A persistent normal ON request is restored only after a fresh recognized
noncritical water level. Normal OFF and safety cutoff are stored immediately.
A sensor-failure maintenance override is never persistent.

Production firmware must not blindly copy the early boot pulse. It must
reconcile EEPROM desired state, fresh local safety state, and actual feedback.

## Local safety behavior

Normal operation is stopped for NO_LIQUID immediately, complete signal loss
immediately, and signal-present UNKNOWN after six seconds.

Cutoff has a minimum 20-second lockout. A later noncritical level clears cutoff
but never restarts the pump automatically. After lockout, Pump Maintenance
Enable may deliberately run the pump despite a bad or missing measurement.
This override is volatile and exempt from automatic correction.

During enforced safety, fresh ON feedback causes another OFF pulse. No more
than 20 corrections are sent per safety episode. Missing feedback produces
FEEDBACK_MISSING_WARNING without a blind repeat. Exhaustion remains latched
until the safety episode ends or restart.

## Pump entities

- Pump Maintenance Enable
- Pump Smart Switch Feedback
- Pump Actual State and Pump Feedback Available
- Pump Cutoff Active and Water Sensor Unavailable Warning
- Pump Button Active
- Pump Control Status and Pump Last Command
- Pump Feedback Latency and Pump Feedback Request Sequence
- Pump Correction Count and Pump Correction Exhausted
- Pump Lockout Remaining

Use the feedback automation described by Test 12r4. Feedback availability is
false on each MQTT connection until HA reports the real state in that session.
It does not expire merely because time passes.

Important statuses:

- BOOT_SAFE_OFF: startup safe state.
- ON_PULSE_ACTIVE / OFF_PULSE_ACTIVE: D11 is HIGH.
- WAITING_FOR_FRESH_FEEDBACK: confirmation pending.
- FEEDBACK_MATCHED / FEEDBACK_MISMATCH_WAITING.
- FEEDBACK_MISSING_WARNING: no fresh feedback within seven seconds.
- SAFETY_OFF_INITIAL / SAFETY_OFF_CORRECTION.
- SAFETY_CORRECTION_EXHAUSTED: 20 retries consumed.
- ENABLE_REJECTED_WAITING_FOR_WATER / ENABLE_REJECTED_LOCKOUT.
- CUTOFF_CLEARED_NO_AUTO_RESTART.
- CONFIG_APPLIED_RAM_ONLY: EEPROM write failed but RAM state is active.
- EXTERNAL_STATE_UPDATED.
- OTA_FORCED_OFF.

## Build

    $env:SKETCH = "sketches/system-tests/21_ha-pump-safety-runtime"
    .\scripts\check-arduino.ps1

## Hardware validation

1. Boot with persisted OFF and ON at valid noncritical water.
2. Verify ON restoration only after a fresh water window.
3. Trigger NO_LIQUID, complete loss, and persistent unclassified signal.
4. Verify cutoff, 20-second lockout, and no automatic restart.
5. Test the volatile post-lockout maintenance override.
6. Return ON feedback during safety and verify the 20-correction limit.
7. Remove feedback and verify one OFF plus warning, not blind repetition.
8. Change the smart switch externally at safe water; only actual state updates.
9. Verify MQTT reconnect sends no pulse and OTA sends OFF before flashing.
10. Repeat I2C detach/recovery and watchdog checks from Test 12r4.