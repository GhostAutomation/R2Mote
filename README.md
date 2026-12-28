# R2Mote

Modular, convention-hardened 2.4 GHz RF remote control ecosystem for life-size astromech and Star Wars droids (built first for **C2B5** and open to the **R2 Builders** community).

## Ecosystem Components & Repository Layout

- **Stage 1 Carrier Boards & PETG Enclosures** ([`hardware/`](./hardware)): Hand-solderable 2-layer KiCad 8.0 / EasyEDA Pro starter projects (`r2mote-lite-carrier/` `90 × 60 mm` and `r2mote-rx-carrier/` `72 × 50 mm` routing all Tier 1 & Tier 2 footprints from Day 1), verified LCSC BOMs (`bom/`), parametric OpenSCAD + watertight 2-manifold `.stl` enclosures (`enclosures/`), and deterministic ERC/DRC/mesh validation (`scripts/validate_hardware.py`).
- **R2Mote Lite & R2Mote RX Firmware Monorepo** ([`firmware/`](./firmware)): Unified ESP-IDF / PlatformIO monorepo (`lite-4mb`, `lite-8mb`, `rx-4mb`, `rx-8mb`) sharing `pins_common.h`, the 26-key `"r2mote"` NVS schema (`0x9000`), Dual-OTA rollback + `0xBEEFCAFE` target sentinels, `< 300 ms` `RTC_NOINIT_ATTR` **Maintenance Mode**, `CPU0` **Bluepad32** wireless gamepad stack (`uni_bt_allowlist` **Convention Lock**), `CPU1` `420,000` baud **Stock ExpressLRS v4** (`333Hz Full`, `Full Res 12ch Mixed`, `CRSF 0x80` `0xF2` telemetry + **Controller Rumble**), onboard `TWAI` CAN bridge (`BoardId::R2MoteRx = 4`, `< 250 ms` **End-to-End Failsafe** + `200 ms` anti-lurch), and shared zero-idle-RAM `I2C` OLED / `SPI` TFT diagnostic OSD.
- **R2Mote Web Flasher & Live Configurator** ([`web-flasher/`](./web-flasher)): Zero-backend GitHub Pages Progressive Web App (`React 19` + `TypeScript` + `esptool-js`) providing client-side `20 KB` ESP-IDF NVS v2 `nvs.bin` synthesis (**Clean Install** vs **Update Firmware Only**), role-filtered Stock ExpressLRS v4 sub-module provisioning (`XR1`/`RP3 V2` `100 mW` on Lite; `XR1`/`RP3 V2`/`RP1`/`RP2` on RX) + 1-click TX Wi-Fi trigger, live WebSerial / **Maintenance Mode** Wi-Fi configuration & telemetry diagnostics, and offline pit-table Service Worker caching.
- **R2MoteDroid** (`libs/r2mote-droid/` — *Tier 2*): Portable C++ client library (`AVR` Arduino Mega 2560, `ESP32`, `RP2040`, `ARM`) providing both classic `USB_Host_Shield_2.0`/SHADOW polling and exact-chord callbacks (`rx.on(...)`) plus explicit haptic notifications (`rx.notify(...)`) over **R2Mote Framed UART** or **CAN**.
- **R2Mote Pro** *(future / paused)*: Full custom handheld transmitter sharing the exact same 2.4 GHz RF link and **R2Mote RX** receiver (`CH10–CH12` and CRSF `0x80` headroom pre-reserved).

## Two-Tier Delivery Roadmap

While the Stage 1 **Carrier Board** PCBs route **all** hardware footprints (`MAX3421E`, `I2C`/`SPI` displays, `2× CAN`, `Serial`, `4× PWM`) from Day 1 so zero PCB respins are required later, firmware and web tooling are delivered in two focused tiers:

1. **Tier 1 — C2B5 Convention MVP** *(Implemented on `main`)*:
   - Stage 1 hand-solderable **Carrier Boards** (`90 × 60 mm` **R2Mote Lite** + `72 × 50 mm` **R2Mote RX**, EasyEDA Pro / KiCad starter archives + verified LCSC BOM) and snap-hatch PETG enclosures ([#12](https://github.com/GhostAutomation/R2Mote/issues/12)).
   - Dual-OTA ESP-IDF monorepo foundation, `"r2mote"` NVS schema, `0xBEEFCAFE` target sentinels, and `< 300 ms` `RTC_NOINIT_ATTR` **Maintenance Mode** ([#13](https://github.com/GhostAutomation/R2Mote/issues/13)).
   - **R2Mote Lite** wireless stack (`4 MB` `ESP32-WROOM-32` DevKit, Bluepad32 PS5/PS4/Xbox `BR/EDR + BLE` with `0x180F` battery service patch, native `uni_bt_allowlist` **Convention Lock**, `< 250 ms` Hop-1 failsafe) ([#14](https://github.com/GhostAutomation/R2Mote/issues/14)).
   - **Stock ExpressLRS v4** 2.4 GHz link (`333Hz Full`, `Full Res 12ch Mixed`, `100 mW` `XR1` / `RP3 V2` `Internal RX_AS_TX`, `CRSF 0x80` `0xF2` telemetry, per-category **Controller Rumble**) ([#15](https://github.com/GhostAutomation/R2Mote/issues/15)).
   - **R2Mote RX** CAN bridge & **C2B5** `KernelApp` integration (`50 Hz` + button-edge `0x100`/`0x101`, `< 250 ms` **End-to-End Failsafe** + `200 ms` anti-lurch, `0x300` battery snooping, `0x310`/`0x311` event telemetry, and built-in single-page diagnostic OSD) ([#16](https://github.com/GhostAutomation/R2Mote/issues/16), [`GhostAutomation/C2B5#3`](https://github.com/GhostAutomation/C2B5/issues/3)).
   - **R2Mote Web Flasher (Core)**: `esptool-js` USB installer (`nvs.bin` synthesis), guided ELRS sub-module flashing, live WebSerial / **Maintenance Mode** NVS configuration, and offline PWA caching ([#17](https://github.com/GhostAutomation/R2Mote/issues/17)).
2. **Tier 2 — Community Ecosystem & Advanced UX** *(Next)*:
   - Plug-in `HW-244` (`MAX3421E`) wired USB-A & Xbox 360 wireless receiver stack (with patched vendored `tusb_xinput`) ([#18](https://github.com/GhostAutomation/R2Mote/issues/18)).
   - Community **R2Mote RX** output drivers (**R2Mote Framed UART**, hardware-inverted `SBUS`, `IBUS`, `CRSF Passthrough`, and `4× PWM` servo outputs) ([#19](https://github.com/GhostAutomation/R2Mote/issues/19)).
   - Standalone multi-platform **`R2MoteDroid`** Arduino/PlatformIO C++ library (`AVR` Mega + `ESP32`/`ARM`) and C2B5 `fx.json`/`sounds.json` export tooling ([#20](https://github.com/GhostAutomation/R2Mote/issues/20)).
   - Betaflight-OSD-style WYSIWYG drag-and-drop multi-page **OSD Layout** editor (`display_layout.json`) and custom sound/FX lookup editor in **R2Mote Web Flasher** ([#21](https://github.com/GhostAutomation/R2Mote/issues/21)).

## Activating GitHub Actions Workflows

Ready-to-run CI and GitHub Pages workflows are staged in `hardware/ci/hardware-ci.yml`, `firmware/ci/firmware-ci.yml`, and `web-flasher/ci/web-flasher.yml`. Promote them to `.github/workflows/` with a user token/SSH key holding `workflows: write`:

```bash
mkdir -p .github/workflows
cp hardware/ci/hardware-ci.yml .github/workflows/hardware-ci.yml
cp firmware/ci/firmware-ci.yml .github/workflows/firmware-ci.yml
cp web-flasher/ci/web-flasher.yml .github/workflows/web-flasher.yml
```

## Architecture Decision Records & Domain Glossary

Domain terminology lives in [`GLOSSARY.md`](./GLOSSARY.md), and architecture exploration is tracked in the [Wayfinder Decision Map](https://github.com/GhostAutomation/R2Mote/issues/1) alongside verified ADRs:

- [ADR 0001: 2.4 GHz Stock ExpressLRS v4 (`Full Res 12ch Mixed`) and CRSF `0x80` Passthrough Telemetry](./docs/adr/0001-24ghz-stock-elrs-v4-full-res-and-crsf-telemetry.md)
- [ADR 0002: R2Mote Lite Classic ESP32 MCU, Optional Plug-In MAX3421E USB Host, 1S Power, and Haptic Vocabulary](./docs/adr/0002-r2mote-lite-esp32-optional-max3421e-and-dual-1s-power.md)
- [ADR 0003: Zero-Backend R2Mote Web Flasher, NVS Runtime Configuration, and Physical Button Bind/OTA Workflow](./docs/adr/0003-static-web-flasher-nvs-split-and-button-ota-workflow.md)
- [ADR 0004: R2Mote RX Classic ESP32 Architecture, Droid Interfaces, Shared Display Footprints, Dual Power, and End-to-End Failsafe](./docs/adr/0004-r2mote-rx-interfaces-shared-display-footprints-and-end-to-end-failsafe.md)
- [ADR 0005: CRSF `0x80` (`0xF2`) Droid Telemetry Schema, Generic Sound/FX Lookup, and Unified OSD Screen Layout Editor](./docs/adr/0005-crsf-0x80-droid-telemetry-schema-lookup-and-osd-editor.md)
- [ADR 0006: `R2MoteDroid` Dual-Style Client Library, Explicit `rx.notify()` Haptics, and C2B5 Native CAN Integration](./docs/adr/0006-r2mote-droid-client-library-and-c2b5-can-integration.md)
- [ADR 0007: Stage 1 Carrier Board Unified GPIO Pinouts, Power/ESD Topologies, BOM, PCB Dimensions, and EasyEDA Pro Workflow](./docs/adr/0007-stage1-carrier-board-pinout-power-bom-and-pcb-layout.md)
