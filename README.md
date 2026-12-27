# R2Mote

Modular, convention-hardened RF remote control ecosystem for life-size astromech and Star Wars droids (built for **C2B5** and the **R2 Builders** community).

## Ecosystem Components

- **R2Mote Lite** (`lite-tx/`): Portable gamepad-to-RF bridge (pocket/belt or controller-clip form factor). Connects to off-the-shelf controllers (Xbox, PlayStation) via short-range Bluetooth or wired USB fallback, transmits commands over a robust RF link, and surfaces droid telemetry via optional OLED/TFT display and controller haptic rumble.
- **R2Mote RX** (`rx/`): Extensible droid-side RF receiver board bridging link commands and telemetry to **CAN bus**, **UART** (binary protocol, CRSF, SBUS), and optional **PWM/PPM** outputs, with an optional on-board diagnostic display.
- **R2Mote Web Flasher** (`web-flasher/`): Browser-based USB/OTA firmware flashing and configuration portal.
- **R2Mote Pro** *(future / paused)*: Full custom handheld transmitter sharing the exact same RF link and **R2Mote RX** receiver.

## Project Exploration & Decision Map

Active architecture exploration is tracked via **Wayfinder** in GitHub Issues (see the open `wayfinder:map` issue) alongside domain definitions in [`GLOSSARY.md`](./GLOSSARY.md) and architecture decision records under `docs/adr/`.
