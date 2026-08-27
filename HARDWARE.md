# HARDWARE.md – Physical build and wiring overview

## Purpose

This document is the central physical wiring reference for AutoTerra.

It summarizes power domains, pin assignments, module wiring, and signal-level rules for building or reviewing the hardware. It does not replace the functional requirements in `SPEC.md`, the module responsibilities in `MODULES.md`, or the validation tracking in `ROADMAP.md`.

## System overview

Arduino Nano 33 IoT is the only target board.

The controller monitors and controls a terrarium with light, fans, water level, water temperature, air climate, RTC, EEPROM, pump relay, and Home Assistant connectivity.

The Arduino performs local hardware control and safety logic. Home Assistant provides configuration, dashboard, schedule triggers, and notifications, but pump safety and hardware-facing control remain local.

## Power domains

- A shared 5 V supply powers the fans and the Arduino Nano 33 IoT through VIN.
- All grounds must be common: supply GND, Nano GND, fan grounds, sensor grounds, relay module ground, and transistor emitter ground.
- Nano 33 IoT logic is 3.3 V.
- The Nano 3V3 pin and all onboard 3.3 V devices share the MPM3610 regulator.
  Its component rating is not an external-current allowance; onboard load and
  transient reserve must be included in the power budget.
- All signals connected directly to Nano pins must be 3.3 V compatible.
- SDA and SCL require effective pull-ups to 3.3 V.
- I2C pull-ups must not expose Nano pins to 5 V.
- The fan PWM line may be pulled up to 5 V only because it is isolated from the Nano GPIO by the 2N3904 transistor collector node.
- Fan tach pull-ups must go to 3.3 V.

### 3.3 V test power budget

The MPM3610 regulator is rated for up to 1.2 A, but that rating is shared by the
entire 3.3 V rail and is not a guaranteed external allowance at the Nano 3V3
pin. The onboard NINA radio creates the dominant transient load.

For the combined hardware tests, use this conservative planning budget:

| Load | Conservative allowance |
|---|---:|
| Nano onboard logic and radio, including WiFi peaks | 400 mA |
| DS3231 and AT24C32 | 5 mA |
| SHT45 | 1 mA |
| TCS34725 sensor with module LED off | 5 mA |
| NTC divider and signal pull-ups | 5 mA |
| CQRobot water-level sensor pending measured current | 50 mA reserve |
| IR LED through 120 ohm and 2N3904 | 16 mA peak during IR marks |
| Planning total | approximately 482 mA |

This is a design allowance, not a measured result. Before production, measure
the external 3V3 load and verify that the 3.3 V rail remains stable during WiFi
transmission and IR sending. If the water-level module or future 3.3 V loads
make the rail approach the regulator or thermal limits, use a separate regulated
3.3 V supply with common ground.

## Complete pin map

```text
D2   DS3231 INT/SQW                 INPUT_PULLUP
D3   IR LED driver                  OUTPUT / handled by IRremote
D4   TCS34725 LED control           OUTPUT, default LOW = LED off, HIGH = LED on
D6   shared fan PWM driver          OUTPUT, inverted through 2N3904
A7   TCS34725 INT                   INPUT_PULLUP, open-drain, interrupt-capable
D8   DS3231 32kHz output            INPUT_PULLUP, optional / prepared
D9   fan 1 tach                     INPUT, external 10 kΩ pull-up to 3.3 V
D10  fan 2 tach                     INPUT, external 10 kΩ pull-up to 3.3 V
D11  smart-switch button relay       OUTPUT, idle LOW; 200 ms OFF / 600 ms ON
A0   NTC water temperature          analog input
A1   water level frequency input    INPUT_PULLUP, interrupt-capable
A4   I2C SDA                        DS3231 / AT24C32 / SHT45 / TCS34725
A5   I2C SCL                        DS3231 / AT24C32 / SHT45 / TCS34725
```

## I2C bus

The I2C bus is on A4/A5. It is not a hot-plug bus: disconnect power before
changing module wiring. Live disconnects are fault-injection tests only and may
interrupt a transaction or hold SDA/SCL LOW. Firmware bus recovery and a
watchdog limit the resulting outage but do not make hot-plugging safe or
supported.

Devices on the bus:

- DS3231 RTC
- AT24C32 EEPROM on the RTC module
- SHT45 air temperature and humidity sensor
- TCS34725 light/color sensor

I2C addresses are validated during hardware and module tests. The SHT45 address may still be hardcoded in firmware later, but the tested hardware confirmed `0x44`.

### Confirmed I2C scan result

A manual I2C scan confirmed the expected external AutoTerra devices.

Confirmed external devices:

- `0x29` TCS34725 color/light sensor
- `0x44` SHT45 / SHT4x air temperature and humidity sensor
- `0x57` AT24C32 EEPROM
- `0x68` DS3231 RTC

Additional addresses seen on the Nano 33 IoT:

- `0x60` likely onboard ATECC608A secure element
- `0x6A` likely onboard LSM6DS3 IMU

These onboard addresses are expected on the Nano 33 IoT and should not be mistaken for extra external AutoTerra modules.

The bus must remain 3.3 V safe for the Nano 33 IoT.

- SDA and SCL require effective pull-ups to 3.3 V.
- The pull-ups may be provided by verified onboard module pull-ups or by external resistors.
- Do not use pull-ups to 5 V on SDA or SCL.
- If multiple breakout boards provide onboard pull-ups, verify the resulting effective pull-up resistance.
- External 4.7 kΩ pull-ups to 3.3 V are a typical starting point only if the bus does not already have suitable pull-ups.
- I2C module supply and pull-ups must not expose Nano pins to 5 V unless proper level shifting or isolation is used.

## Module wiring overview

| Module | Power | Signal pins | Notes |
|---|---|---|---|
| DS3231 + AT24C32 | 3.3 V safe module supply | A4 SDA, A5 SCL, D2 INT/SQW, D8 32kHz optional | RTC alarms use D2. AT24C32 shares I2C. D8 is prepared only. |
| SHT45 | 3.3 V safe module supply | A4 SDA, A5 SCL | Air temperature and humidity. Tested hardware confirmed address `0x44`; firmware may hardcode it later. |
| TCS34725 AngelTCS34725US / TCS34725FN | 3.3 V safe module supply | A4 SDA, A5 SCL, D4 LED, A7 INT | D4 LOW = LED off, HIGH = LED on. INT is active-LOW/open-drain; A7 uses INPUT_PULLUP and supports `attachInterrupt()`. |
| B3950 10K NTC | 3.3 V divider supply | A0 | 3.3 V -> 8.2 kΩ reference resistor -> A0 -> B3950 NTC -> GND. |
| CQRobot multi-point liquid level sensor | Sensor supply per module requirements, output must be 3.3 V safe | A1 | Frequency-output sensor, not I2C. A1 uses INPUT_PULLUP and supports the required interrupt. |
| Two Noctua NF-A4x20 5V PWM fans | +5 V fan supply | D6 PWM driver, D9 fan 1 tach, D10 fan 2 tach | Shared 2N3904 PWM driver, separate tach inputs. |
| Smart-switch button relay | Relay module supply per module requirements | D11 | Potential-free contact operates only the isolated smart-switch button input. Idle LOW; 200 ms OFF, 600 ms ON. |
| IR LED driver | Nano 3V3 rail | D3 through separate 2N3904 driver | 940 nm LED, 120 ohm series resistor, 2.2 kohm base resistor, optional 10 kohm base pulldown. |

## Fan wiring

Fan power:

- both fan yellow wires connect to +5 V,
- both fan black wires connect to common GND.

Shared PWM driver:

- both blue PWM wires connect to the shared fan PWM collector node,
- the shared PWM collector node is pulled up to +5 V with 2.2 kΩ,
- D6 drives the 2N3904 base through 2.2 kΩ,
- 2N3904 emitter connects to GND,
- 2N3904 collector connects to the shared fan PWM node,
- 10 kΩ base pulldown connects base to GND,
- the driver is inverting.

Tach wiring:

- fan 1 green tach wire connects to D9,
- fan 2 green tach wire connects to D10,
- each tach line has its own 10 kΩ pull-up to 3.3 V,
- tach outputs must not be tied together,
- tach pull-ups must not connect to 5 V.

## Water level sensor wiring

- Signal output connects to A1.
- A1 is configured as INPUT_PULLUP.
- The sensor is a frequency-output sensor, not I2C.
- The sensor output connected to A1 must be 3.3 V compatible.

## Pump smart-switch wiring

- D11 drives the logic input of a 3.3 V-compatible relay module.
- The potential-free relay contact connects only to the isolated local
  pushbutton input of the pump smart switch.
- D11 remains LOW at idle. HIGH for 200 ms requests OFF; HIGH for 600 ms
  requests ON.
- The smart switch carries the 230 V pump load. The relay no longer switches
  pump mains directly.
- The 0.1 uF + 100 ohm mains-rated RC snubber remains parallel to the pump or
  switched pump outlet.
- Relay, smart switch, snubber, enclosure, isolation, clearances, and strain
  relief remain hardware safety responsibilities.
- Keep the low-voltage controller physically separated from the mains switching
  assembly. A conductive shield is useful only when safely bonded and when all
  required mains clearances are preserved.
- System Test 12r8 measures pulse recognition, feedback latency, load context,
  EMI effects, and subsystem counters. Its Pump Connected marker is context
  only.
- System Test 21r1 validates local PumpSafety using actual-state feedback.
- A smart switch can retain ON while the Arduino is unpowered. Firmware safety
  is therefore local only while the controller has power; the final hardware
  design must explicitly accept or mitigate this limitation.
- In the hardware test, boot and OTA send an early OFF pulse. Production startup
  instead waits for actual-state feedback and reconciles it with the persisted
  desired state after a fresh water safety check.
- The diagnostic event marker remains at AT24C32 address 0x0200; config and
  runtime remain at 0x0000 and 0x0100.
## Light sensor wiring

The AngelTCS34725US / TCS34725FN module uses I2C plus LED and INT pins:

- SDA connects to A4,
- SCL connects to A5,
- LED control connects to D4,
- D4 HIGH = LED on,
- D4 LOW = LED off,
- INT connects to A7,
- INT is active LOW and open-drain,
- A7 uses `INPUT_PULLUP` with a falling-edge interrupt,
- D7 is not used for TCS INT because the official Nano 33 IoT SAMD variant marks D7 as `EXTERNAL_INT_NONE`.

## RTC and EEPROM wiring

- DS3231 and AT24C32 share I2C on A4/A5.
- DS3231 INT/SQW connects to D2 with INPUT_PULLUP.
- DS3231 32kHz output connects to D8 with INPUT_PULLUP.
- D8 is optional/prepared.
- No interrupt shall be attached to DS3231 32kHz in v1.

## Analog water temperature wiring

- B3950 10K NTC connects to A0 through a voltage divider.
- The divider uses an 8.2 kΩ upper reference resistor from 3.3 V to A0.
- The NTC divider is powered from the Nano 3.3 V domain.
- Nominal thermistor resistance is 10 kΩ.
- B value is 3950.
- Nominal temperature is 25 °C.
- AREF is not connected in v1.
- Do not connect an external 3.3 V reference to AREF unless the firmware explicitly configures and validates external analog reference use.

Wiring:

```text
3.3 V -> 8.2 kΩ -> A0 -> B3950 NTC -> GND
```

The 8.2 kΩ resistor is the upper reference leg, and the NTC is the lower leg to GND.

## IR output wiring

The 940 nm IR LED is rated for 20 mA with a forward voltage of 1.2-1.5 V.
Nano 33 IoT GPIO is limited to 7 mA per pin, so the LED must not be driven
directly from D3.

Use a separate 2N3904 NPN low-side driver:

    Nano 3V3
      -> 120 ohm, 0.25 W series resistor
      -> IR LED anode (normally long lead)
    IR LED cathode (normally short lead / flat package side)
      -> 2N3904 collector
    2N3904 emitter
      -> common GND
    D3
      -> 2.2 kohm base resistor
      -> 2N3904 base
    optional 10 kohm pulldown
      -> 2N3904 base to common GND

- D3 remains the IRremote send pin.
- The transistor stage is logically active HIGH: D3 HIGH turns the LED on, so
  IRremote uses its normal output polarity.
- The 120 ohm resistor limits LED current to approximately 13-16 mA across the
  stated forward-voltage range, assuming about 0.2 V transistor saturation.
- The IR LED current comes from the shared Nano 3V3 rail, not from D3. D3
  supplies only approximately 1.2 mA of transistor base current through 2.2
  kohm.
- The IR load is present only during short modulated frames. Do not increase its
  current without checking the total 3.3 V rail under WiFi transmit load.
- This requires a separate transistor from the D6 fan PWM driver.
- Verify the actual transistor lead order from its datasheet; TO-92 pinouts can
  differ by manufacturer.
- No flyback diode is required for an LED load.
- Do not move D3 unless explicitly decided.

## Signal-level rules

- Nano 33 IoT GPIO is 3.3 V logic.
- Direct Nano inputs must not be pulled to 5 V.
- SDA and SCL require effective pull-ups to 3.3 V.
- I2C pull-ups must be 3.3 V safe and must not pull SDA or SCL to 5 V.
- External 4.7 kΩ pull-ups to 3.3 V are only a typical starting point when suitable onboard pull-ups are not already present.
- Fan tach pull-ups must be 3.3 V.
- Fan PWM pull-up may be 5 V only at the isolated transistor collector / fan PWM node.
- All grounds must be common.

## Safety notes

- Pump mains voltage must be treated as dangerous.
- Firmware documentation cannot replace safe electrical construction.
- Relay/contact rating is not the only safety requirement.
- Enclosure, isolation, strain relief, fuse/protection, cable routing, and legal/electrical safety rules must be handled outside firmware.

## Open hardware validation items

Relevant hardware checks are tracked in `ROADMAP.md`. The most important hardware-facing items are:

- 25 kHz fan PWM on Nano 33 IoT / SAMD21,
- fan PWM signal quality with both fans connected,
- fan tach readings,
- minimum fan PWM percent,
- PWM-to-RPM table,
- required water level sensor mounting height in the real tank,
- real levels for pump warning and stop,
- TCS34725 Clear-channel behavior in the actual room,

- DS3231 32kHz behavior if ever used,
- I2C bus voltage safety,
- relay wiring and mains safety.
