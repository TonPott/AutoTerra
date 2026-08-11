# Arduino sketches

All compileable Arduino sketches are grouped here by purpose.

- [Alpha firmware](alpha/AutoTerraController/) contains the production placeholder and Arduino profile.
- [Hardware tests](hardware-tests/README.md) validate individual modules and electrical assumptions.
- [System tests](system-tests/README.md) are the cumulative Home Assistant, MQTT, OTA, sensor, and actuator integration stages.

The default compile command builds the alpha firmware. Set SKETCH to a complete
numbered hardware- or system-test folder to compile a test. Folder names and
their primary .ino files intentionally match so every test opens directly in
the Arduino IDE.