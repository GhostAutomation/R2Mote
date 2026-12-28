# R2Mote

Modular, convention-hardened 2.4 GHz RF remote control ecosystem for life-size astromech and Star Wars droids (built first for **C2B5** and open to the **R2 Builders** community).

## Ecosystem Components

- **R2Mote Lite** (`lite-tx/`): Portable pocket/belt gamepad-to-RF bridge (with optional controller-clip mount). Connects wirelessly to off-the-shelf controllers (PS5 DualSense, PS4 DualShock 4, Xbox Series/One via Bluetooth Classic + BLE under **Convention Lock**, with an optional plug-in `MAX3421E` female USB-A Host module for wired USB and Xbox 360 wireless receiver fallback), transmits commands over unmodified 2.4 GHz **Stock ExpressLRS v4** (`100 mW` Dynamic Power), and surfaces **Droid Telemetry** via optional `I2C`/`SPI` display and per-category configurable **Controller Rumble**.
- **R2Mote RX** (`rx/`): Universal droid-side RF receiver board bridging **R2Mote Lite** (and future **R2Mote Pro**) to **CAN bus**, **R2Mote Framed UART**, hardware-inverted **SBUS**, **IBUS**, **CRSF Passthrough**, and isolated **4× PWM** servo/ESC outputs, enforcing deterministic `< 250 ms` **End-to-End Failsafe** and optional on-board display diagnostics.
- **R2MoteDroid** (`libs/r2mote-droid/`): Portable C++ client library (`AVR` Arduino Mega 2560, `ESP32`, `RP2040`, `ARM`) providing both classic `USB_Host_Shield_2.0`/SHADOW polling and exact-chord callbacks (`rx.on(...)`) plus explicit haptic notifications (`rx.notify(...)`) over **R2Mote Framed UART** or **CAN**.
- **R2Mote Web Flasher** (`web-flasher/`): Zero-backend GitHub Pages PWA for `esptool-js` USB flashing, guided ExpressLRS v4 sub-module provisioning, live WebSerial / **Maintenance Mode** Wi-Fi NVS configuration, and **OSD Layout** customization.
- **R2Mote Pro** *(future / paused)*: Full custom handheld transmitter sharing the exact same 2.4 GHz RF link and **R2Mote RX** receiver (`CH10–CH12` and CRSF `0x80` headroom pre-reserved).

## Two-Tier Delivery Roadmap

While the Stage 1 **Carrier Board** PCBs route **all** hardware footprints (`MAX3421E`, `I2C`/`SPI` displays, `2× CAN`, `Serial`, `4× PWM`) from Day 1 so zero PCB respins are required later, firmware and web tooling are delivered in two focused tiers:

1. **Tier 1 — C2B5 Convention MVP**:
   - Stage 1 hand-solderable **Carrier Boards** (`90 × 60 mm` **R2Mote Lite** + `72 × 50 mm` **R2Mote RX**, EasyEDA Pro / KiCad starter archives + verified LCSC BOM) and snap-hatch PETG enclosures.
   - **R2Mote Lite** wireless stack (`4 MB` `ESP32-WROOM-32` DevKit, Bluepad32 PS5/PS4/Xbox `BR/EDR + BLE`, native `uni_bt_allowlist` **Convention Lock**, per-category **Controller Rumble**, `< 250 ms` Hop-1 failsafe).
   - **Stock ExpressLRS v4** 2.4 GHz link (`333Hz Full`, `Full Res 12ch Mixed`, `100 mW` `XR1` / `RP3 V2` `Internal RX_AS_TX`, `CRSF 0x80` `0xF2` telemetry).
   - **R2Mote RX** CAN bridge & **C2B5** `KernelApp` integration (`50 Hz` + button-edge `0x100`/`0x101`, `< 250 ms` **End-to-End Failsafe** + `200 ms` anti-lurch, `0x300` battery snooping, `0x310`/`0x311` event telemetry, and built-in single-page diagnostic OSD).
   - **R2Mote Web Flasher (Core)**: `esptool-js` USB installer (`nvs.bin` synthesis), guided ELRS sub-module flashing, and live WebSerial / **Maintenance Mode** NVS configuration.
2. **Tier 2 — Community Ecosystem & Advanced UX**:
   - Plug-in `HW-244` (`MAX3421E`) wired USB-A & Xbox 360 wireless receiver stack (with patched vendored `tusb_xinput`).
   - Community **R2Mote RX** output drivers (**R2Mote Framed UART**, hardware-inverted `SBUS`, `IBUS`, `CRSF Passthrough`, and `4× PWM` servo outputs).
   - Standalone multi-platform **`R2MoteDroid`** Arduino/PlatformIO C++ library (`AVR` Mega + `ESP32`/`ARM`) and C2B5 `fx.json`/`sounds.json` export tooling.
   - Betaflight-OSD-style WYSIWYG drag-and-drop multi-page **OSD Layout** editor (`display_layout.json`) and custom sound/FX lookup editor in **R2Mote Web Flasher**.

## Architecture Decision Records & Domain Glossary

Domain terminology lives in [`GLOSSARY.md`](./GLOSSARY.md), and architecture exploration is tracked in the [Wayfinder Decision Map](https://github.com/GhostAutomation/R2Mote/issues/1) alongside verified ADRs:

- [ADR 0001: 2.4 GHz Stock ExpressLRS v4 (`Full Res 12ch Mixed`) and CRSF `0x80` Passthrough Telemetry](./docs/adr/0001-24ghz-stock-elrs-v4-full-res-and-crsf-telemetry.md)
- [ADR 0002: R2Mote Lite Classic ESP32 MCU, Optional Plug-In MAX3421E USB Host, 1S Power, and Haptic Vocabulary](./docs/adr/0002-r2mote-lite-esp32-optional-max3421e-and-dual-1s-power.md)
- [ADR 0003: Zero-Backend R2Mote Web Flasher, NVS Runtime Configuration, and Physical Button Bind/OTA Workflow](./docs/adr/0003-static-web-flasher-nvs-split-and-button-ota-workflow.md)
- [ADR 0004: R2Mote RX Classic ESP32 Architecture, Droid Interfaces, Shared Display Footprints, Dual Power, and End-to-End Failsafe](./docs/adr/0004-r2mote-rx-interfaces-shared-display-footprints-and-end-to-end-failsafe.md)
- [ADR 0005: CRSF `0x80` (`0xF2`) Droid Telemetry Schema, Generic Sound/FX Lookup, and Unified OSD Screen Layout Editor](./docs/adr/0005-crsf-0x80-droid-telemetry-schema-lookup-and-osd-editor.md)
- [ADR 0006: `R2MoteDroid` Dual-Style Client Library, Explicit `rx.notify()` Haptics, and C2B5 Native CAN Integration](./docs/adr/0006-r2mote-droid-client-library-and-c2b5-can-integration.md)
- [ADR 0007: Stage 1 Carrier Board Unified GPIO Pinouts, Power/ESD Topologies, BOM, PCB Dimensions, and EasyEDA Pro Workflow](./docs/adr/0007-stage1-carrier-board-pinout-power-bom-and-pcb-layout.md)
