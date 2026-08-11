# HA pump safety integration

Test 12 keeps all behavior from Test 11 and adds local pump relay safety logic.
The goal is to validate the production safety shape before any production module
is written: Home Assistant may request the pump, but the Arduino owns the final
relay decision.

## Wiring and safety assumptions

All Test 11 wiring remains unchanged.

Additional pump relay wiring:

```text
D11 -> relay module logic input
GND -> relay module GND / common system GND
Relay module supply -> per relay module requirements
```

The sketch assumes an Arduino-ready relay module with active-HIGH logic:

```cpp
PUMP_RELAY_ACTIVE_HIGH = true
LOW  -> pump off
HIGH -> pump on
```

Run this test first with no mains load, or with a safe low-voltage indicator
load. Confirm the relay module input polarity before connecting any real pump.
Firmware can only command the relay; it cannot make mains wiring safe. Enclosure,
isolation, strain relief, fusing/protection, and legal/electrical safety remain
hardware responsibilities.

## Pump safety model

The pump relay is initialized to off before network setup. D11 is never left as a
floating control pin after `setup()` starts. `Pump Maintenance Enable` is stored in the
EEPROM config blob only for the normal safe request. A restored ON request can
energize D11 only after a fresh valid non-critical water level measurement.

Home Assistant publishes a user request through `Pump Maintenance Enable`, but the actual D11
relay state is calculated locally:

- valid non-critical water level + `Pump Maintenance Enable` ON -> relay ON,
- transient `UNKNOWN` level with a running sensor retains the previous water
  confirmation for up to three 2 s measurement windows and does not immediately
  switch the relay off,
- persistent unclassified frequency after that grace period is treated as a
  sensor fault and switches normal pump operation off,
- `NO_LIQUID` water level -> relay OFF, `Pump Cutoff Active` ON, and a 20 s lockout starts,
- during the 20 s lockout, `Pump Maintenance Enable` ON is rejected,
- after the lockout, cutoff follows the measured water level again and may remain ON while `NO_LIQUID` is measured,
- cutoff clears only after a valid noncritical measurement, not on `UNKNOWN` or
  signal loss,
- after the lockout, `Pump Maintenance Enable` ON can consciously override the measured level for maintenance/diagnostics,
- maintenance/sensor-failure override is RAM-only and is cleared by Arduino restart,
- cutoff also persists `Pump Maintenance Enable` OFF so the pump cannot auto-restart after a cutoff.

`Pump Actual State` is the relay command state, not an electrical feedback signal
from the pump or relay contacts.

## Home Assistant entities

Test 12 explicitly allocates 50 ArduinoHA entity slots: the 46 entities from Test
11 plus these four entities. Its EEPROM config blob version is `2` because it
adds persistent `pump_enable` to the Test 11 fan config fields:

| Object ID | Type | Meaning |
|---|---|---|
| `terrarium_pump_enable` | Switch | HA maintenance/diagnostic pump request; displayed as `Pump Maintenance Enable` |
| `terrarium_pump_cutoff_active` | Binary sensor | Local no-liquid cutoff latch |
| `terrarium_pump_actual_state` | Binary sensor | D11 relay command state |
| `terrarium_water_sensor_unavailable_warning` | Binary sensor | Water level sensor invalid/unavailable warning near pump control |

## Expected Serial output

With Serial attached, expect lines like:

```text
AutoTerra hardware test 12: pump safety
PUMP,state,request=OFF,actual=OFF,cutoff=0,lockout=0,sensor_unavailable=1,sensor_override=0
PUMP,relay=ON
STATUS,uptime_s=120,...,pump_request=1,pump_actual=1,pump_cutoff=0,water_sensor_unavailable=0
```

Serial remains optional. Setup waits only briefly and never blocks forever for
Serial.

## Compile and OTA upload

Compile locally:

```powershell
$env:SKETCH = "sketches/system-tests/12_ha-pump-safety"
.\scripts\check-arduino.ps1
```

The resulting binary is under `.build\sketches_system-tests_12_ha-pump-safety\`.

Find `arduinoOTA.exe` with one of these commands:

```powershell
Get-ChildItem "$env:LOCALAPPDATA\Arduino15" -Recurse -Filter arduinoOTA.exe
Get-ChildItem $env:AUTOTERRA_ARDUINO_HOME -Recurse -Filter arduinoOTA.exe
```

Upload over OTA:

```powershell
& "<path-to-arduinoOTA.exe>" -address <ota-host-or-ip> -port 65280 -username arduino -password "<ota-password>" -sketch ".build\sketches_system-tests_12_ha-pump-safety\12_ha-pump-safety.ino.bin" -upload /sketch -b
```

Use the configured OTA host name from `AUTOTERRA_OTA_HOSTNAME` when mDNS name
resolution is available.

## Validation checklist before Test 13

- Sketch boots and stays reachable with Serial detached.
- All 50 entities are discovered.
- D11 safe default is pump off with the relay test load.
- With valid non-critical water level, `Pump Maintenance Enable` ON turns `Pump Actual State`
  ON and OFF follows the switch.
- A transition between any two recognized noncritical levels may pass through
  UNKNOWN for up to three measurement windows without switching the relay off.
- A continuously unclassified nonzero signal switches normal operation off
  after approximately 6 s and activates the sensor warning.
- Complete signal loss switches normal operation off immediately.
- `NO_LIQUID` immediately turns the relay OFF, sets `Pump Cutoff Active` ON,
  starts the 20 s lockout, and clears and persists `Pump Maintenance Enable` OFF.
- During the 20 s lockout, `Pump Maintenance Enable` ON is rejected and the relay stays OFF.
- After the lockout, `Pump Cutoff Active` follows the measured level again and may remain ON while `NO_LIQUID` is measured.
- After the lockout, UNKNOWN and signal loss do not clear `Pump Cutoff Active`;
  a valid noncritical measurement does.
- After the lockout, `Pump Maintenance Enable` ON can consciously override the measured level
  for maintenance/diagnostics and turn the relay ON without persisting that ON.
- Maintenance/sensor-failure override is gone after Arduino restart.
- A normal persisted `Pump Maintenance Enable` ON survives restart but keeps D11 OFF until a
  fresh valid non-critical water level has been measured.
- MQTT restart republishes pump request, actual state, cutoff, and warning.
- OTA remains usable while pump safety is active.
- Test 11 EEPROM behavior and all earlier sensor/RTC/IR/fan functions continue.
