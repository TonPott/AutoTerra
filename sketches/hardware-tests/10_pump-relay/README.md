# Pump smart-switch button relay

## Purpose

- Verify the 3.3 V relay module input on D11.
- Verify D11 LOW as the idle and reset-safe state.
- Verify that the potential-free relay contact operates only the local
  pushbutton input of the pump smart switch.
- Measure 200 ms OFF and 600 ms ON pulses.

The relay no longer switches the pump mains load directly. The smart switch
carries the pump and its mains-rated RC snubber.

## Wiring summary

- Relay module logic input -> D11.
- Relay contact -> isolated smart-switch button input.
- D11 LOW -> contact open.
- D11 HIGH for 200 ms -> deterministic OFF request.
- D11 HIGH for 600 ms -> deterministic ON request.
- Shared low-voltage ground only where required by the relay input stage.

## Expected result

- D11 stays LOW at boot and between pulses.
- Both pulse lengths are recognized reliably with margin around the smart
  switch's 500 ms threshold.
- Relay contact activity cannot inject mains current into Nano wiring.

## Safety

The smart switch, pump cable, snubber, enclosure, isolation, strain relief, and
all 230 V wiring remain mains-safety work. Firmware cannot make them safe.
Validate the snubber rating for continuous 230 V AC use.

System Test 12r4 performs the full pulse, latency, feedback, load, EMI, and
subsystem diagnostic. System Test 21 validates local PumpSafety.