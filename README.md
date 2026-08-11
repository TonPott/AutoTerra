# Automated Terrarium

Arduino Nano 33 IoT firmware project for an automated terrarium controller.

The controller is intended to monitor and control a terrarium with a small water feature. It communicates with Home Assistant over MQTT, while keeping essential hardware safety and fallback behavior local on the Arduino.

## Project Status

This repository is currently in the design and documentation phase.

Production firmware should not be implemented until the documentation set has been reviewed and accepted:

- `SPEC.md`
- `MODULES.md`
- `entity-model.md`
- `libraries.txt`
- `HA_DASHBOARD.md`
- `HA_AUTOMATIONS.md`
- `AGENTS.md`

The production firmware sketch lives under `sketches/alpha/AutoTerraController/` and is only a compileable placeholder at this stage.

## Main Goals

The controller shall:

- drive the terrarium light by IR remote commands,
- execute local fades between light presets,
- support manual light control, stand-alone light scheduling, and Home Assistant triggered scheduling,
- measure air temperature and humidity with a Sensirion SHT45,
- measure water temperature with a B3950 10K NTC thermistor,
- measure water level with a frequency-output liquid level sensor,
- control two Noctua 5 V PWM fans,
- monitor both fans by their tachometer outputs,
- locally shut down the pump on critical water level,
- verify simple light on/off state using a TCS34725 light sensor,
- keep time with a DS3231 RTC,
- store persistent configuration in the AT24C32 EEPROM on the RTC module,
- synchronize the RTC once per day from NTP,
- publish sensor values, state, availability, warnings, and faults to Home Assistant.

## Hardware Summary

Target board:

- Arduino Nano 33 IoT

Main external modules:

- DS3231 RTC module with AT24C32 EEPROM
- Sensirion SHT45 temperature/humidity sensor
- B3950 10K NTC thermistor for water temperature
- CQRobot multi-point photoelectric liquid level sensor with frequency output
- CQRobot/Adafruit-compatible TCS34725 light/color sensor
- two Noctua NF-A4x20 5V PWM fans with a shared transistor-buffered PWM line and separate tach inputs
- pump relay module using 3.3 V logic
- IR LED driver circuit for the remote-controlled lamp

## Documentation Map

- `SPEC.md` - complete functional specification
- `MODULES.md` - firmware module responsibilities and interfaces
- `entity-model.md` - Home Assistant entity model
- `HA_DASHBOARD.md` - initial dashboard design ideas
- `HA_AUTOMATIONS.md` - Home Assistant automation responsibilities
- `HARDWARE.md` - physical build, wiring, pin map, and signal-level overview
- `ROADMAP.md` - open tasks, validation work, risks, and implementation phases
- `DECISIONS.md` - accepted design decisions and rationale
- `AGENTS.md` - Codex working rules for this repository
- `libraries.txt` - required Arduino libraries and their roles
- `sketches/alpha/AutoTerraController/` - production firmware sketch and Arduino profile
- `sketches/hardware-tests/` - numbered module-level hardware validation sketches
- `sketches/system-tests/` - numbered cumulative Home Assistant/MQTT/OTA integration sketches

## Important Design Decisions

- The Arduino is the local hardware controller and safety layer.
- Home Assistant is the configuration, dashboard, and automation layer.
- The controller must remain locally safe when WiFi, MQTT, or Home Assistant is unavailable.
- Persistent data is read from EEPROM at boot and copied into RAM. During runtime, RAM is the active source of truth.
- Normal configuration changes update RAM immediately, mark EEPROM config dirty, and are written after a 10 minute batching delay. Runtime recovery data may use separate timing.
- No custom MQTT payload model is planned for v1. Use ArduinoHA entities.
- Text-like status messages are allowed through a sensor entity because a separate test confirmed this works with the chosen Home Assistant setup.

## Local Setup

Arduino CLI setup is a one-time local machine preparation step. The setup
scripts prepare the shared Arduino CLI toolchain used by all AutoTerra
worktrees on the same machine.

Windows:

```powershell
.\scripts\setup-arduino.ps1
```

Linux / Codex Cloud / GitHub Actions:

```bash
./scripts/setup-arduino.sh
```

The setup scripts may use the network to update Arduino indexes, install the
Nano 33 IoT core, and install the libraries listed in
`sketches/alpha/AutoTerraController/sketch.yaml`.

By default, the shared Arduino CLI home is:

- Windows: `%LOCALAPPDATA%\AutoTerra\arduino-cli`
- Linux/macOS: `$HOME/.cache/autoterra/arduino-cli`

Set `AUTOTERRA_ARDUINO_HOME` to use a different shared toolchain location.
This directory is intentionally persistent across Codex worktrees.

## Compile Check

Compile checks should not download, install, or update anything. They generate
an ignored worktree-local Arduino CLI config at `.local/arduino-cli.yaml` that
points to the shared toolchain directories, then compile the selected sketch
with explicit ignored build output under `.build/` and build-cache configuration
pointing to `.arduino-cache/`. Checks compile with `--fqbn` instead of Arduino
CLI profiles so that profile dependency handling cannot install anything during
a normal compile check.

Windows:

```powershell
.\scripts\check-arduino.ps1
```

Linux / Codex Cloud / GitHub Actions:

```bash
./scripts/check-arduino.sh
```

The default FQBN is `arduino:samd:nano_33_iot`.
Root compile checks use `sketches/alpha/AutoTerraController/` as the default production sketch. Numbered hardware and system tests can be compiled by setting `SKETCH` to the complete folder below `sketches/hardware-tests/` or `sketches/system-tests/`.

Windows hardware-test compile:

```powershell
$env:SKETCH = "sketches/hardware-tests/01_i2c-bus-scan"
.\scripts\check-arduino.ps1
```

Linux/macOS hardware-test compile:

```bash
SKETCH=sketches/hardware-tests/01_i2c-bus-scan ./scripts/check-arduino.sh
```

If a compile check reports that the Arduino toolchain is not prepared, run the
setup script once and retry the compile check.

## Cleanup

Worktree-local generated files can be removed safely with:

```powershell
.\scripts\cleanup-worktree.ps1
```

```bash
./scripts/cleanup-worktree.sh
```

The Codex App cleanup script, if configured, should use only the worktree
cleanup script. It removes `.build/`, `.arduino-cache/`, and `.local/` from the
current worktree, also removes legacy `.arduino/` worktree-local data, and does
not touch the shared Arduino CLI toolchain.

The shared Arduino CLI toolchain should not be removed by automatic Codex
cleanup. For manual project-end cleanup only, remove it with:

```powershell
.\scripts\cleanup-arduino-toolchain.ps1
```

```bash
./scripts/cleanup-arduino-toolchain.sh
```

These manual toolchain cleanup scripts ask for confirmation and warn that the
next setup will need to download cores and libraries again.

## Build Order

1. Finish and review documentation.
2. Create a small proof of concept for uncertain hardware or library behavior if needed.
3. Implement modules one by one.
4. Integrate Home Assistant entities.
5. Test safety and fallback behavior.
6. Tune dashboard and automations after firmware entities are stable.

Hardware tests and uploads are intentionally local tasks. CI and the provided scripts only verify that the firmware compiles.
