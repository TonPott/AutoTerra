# TCS34725

## Purpose

- Verify TCS34725 / AngelTCS34725US communication.
- Read Clear raw value.
- Test LED control on D4.
- Validate active-LOW data-ready interrupt behavior on A7.

## Hardware under test

- AngelTCS34725US / TCS34725FN
- Arduino Nano 33 IoT

## Related documentation

- [`../../../HARDWARE.md`](../../../HARDWARE.md)
- [`../../../SPEC.md`](../../../SPEC.md)
- [`../../../ROADMAP.md`](../../../ROADMAP.md)
- [`../../../libraries.txt`](../../../libraries.txt)

## Wiring summary

- A4/A5 = I2C
- D4 = LED control, LOW off, HIGH on
- A7 = INT, open-drain, `INPUT_PULLUP`

## Planned sketch behavior

- Initialize sensor.
- Print raw Clear value.
- Optionally print RGB, lux, and color temperature.
- Toggle LED using D4.
- Observe the difference between LED off/on if useful.
- Attach a falling-edge interrupt on A7.
- Keep the ISR limited to a flag.
- Read RGBC registers with `getRawData_noDelay()` only after the interrupt flag is set.
- Clear the TCS interrupt after each completed read.

## Expected result

- Clear raw values are readable.
- LED control works as documented.
- Useful on/off threshold behavior can be evaluated in the real room.

## Safety notes

- Confirm I2C and INT lines are 3.3 V safe.
- Avoid looking directly into bright LEDs during close-up testing.

## Result notes

Partial result from the combined HA water/TCS test:

- The initially observed always-on LED state was not reproducible.
- With the module LED/control pin connected to D4 and D4 commanded LOW, the LED
  remains off as intended.
- A7 is now integrated as an active-LOW data-ready interrupt in the combined
  test and awaits real-hardware validation.
