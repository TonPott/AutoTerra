# IR output

## Purpose

- Verify IRremote output on D3.
- Confirm basic IR command sending to the terrarium lamp.
- Validate that D3 remains suitable for the IR LED driver.

## Hardware under test

- IR LED driver circuit
- Terrarium lamp receiver
- Arduino Nano 33 IoT

## Related documentation

- [`../../../HARDWARE.md`](../../../HARDWARE.md)
- [`../../../SPEC.md`](../../../SPEC.md)
- [`../../../ROADMAP.md`](../../../ROADMAP.md)
- [`../../../libraries.txt`](../../../libraries.txt)

## Wiring summary

Use a separate 2N3904 NPN low-side driver. Do not connect the 20 mA IR LED
directly to D3.

    Nano 3V3
      -> 120 ohm series resistor
      -> IR LED anode
    IR LED cathode
      -> 2N3904 collector
    2N3904 emitter
      -> common GND
    D3
      -> 2.2 kohm resistor
      -> 2N3904 base
    optional 10 kohm resistor
      -> base to common GND

The LED is 940 nm, rated for 20 mA, with 1.2-1.5 V forward voltage. The driver
uses normal active-HIGH IRremote polarity. Verify LED polarity and the specific
2N3904 lead order before applying power.

## Planned sketch behavior

- Send one or more known test commands.
- Keep command spacing safe.
- Print sent command names/codes.
- Confirm lamp reaction manually.

## Expected result

- Lamp reacts to known IR commands.
- D3 output works with IRremote.
- Command spacing is adequate.

## Safety notes

- Avoid rapid repeated commands that could stress the lamp controller.
- Confirm the IR LED driver circuit is wired correctly before uploading.
- Do not exceed the LED's 20 mA rating without a separate pulsed-current rating
  from its datasheet.

## Result notes

TODO: Add measured results after hardware test.
