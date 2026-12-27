# ADR 0003: Zero-Backend R2Mote Web Flasher, NVS Runtime Configuration, and Physical Button Bind/OTA Workflow

- **Status**: Accepted
- **Date**: 2026-12-27
- **Deciders**: Romain Prevot
- **Context Ticket**: [Select R2Mote Web Flasher, OTA workflow, and compile-flag vs runtime NVS split](https://github.com/GhostAutomation/R2Mote/issues/8)
- **Research Basis**: [Research: Browser Web Flasher, OTA, and dynamic compile-flag vs runtime configuration](https://github.com/GhostAutomation/R2Mote/issues/4)

## Context

Following the selection of Stock ExpressLRS v4 over 420,000 baud CRSF UART ([ADR 0001](./0001-24ghz-stock-elrs-v4-full-res-and-crsf-telemetry.md)) and the `ESP32-WROOM-32E-N8` host architecture for **R2Mote Lite** ([ADR 0002](./0002-r2mote-lite-esp32-optional-max3421e-and-dual-1s-power.md)), **R2Mote** needs a cohesive flashing, configuration, radio-binding, and firmware-update workflow accessible to R2 Builders who have no prior FPV drone or PlatformIO toolchain experience.

Four engineering trade-offs had to be settled:

1. **Static Browser Synthesis vs Self-Hosted Cloud Build**:
   - On-demand Cloud Build servers (Betaflight / ESPHome style) were created for Flash-starved `512 KB` STM32 flight controllers, but require `2–4 vCPU` and `2–4 GB RAM` per worker, incur `60–180 s` cold ESP32 compile times (`4–20 s` warm `ccache` + `3–8 s` single-threaded `ld`), fail offline at conventions, and introduce `-D` / build-hook attack surfaces.
   - On ESP32, linking all display drivers (`U8g2` I2C OLED + `LovyanGFX` SPI TFT) and all **R2Mote RX** output drivers (`TWAI` CAN + GPIO-inverted `SBUS`/`UART` + `LEDC` PWM) into a single firmware adds `< 125 KB` of Flash and consumes **`0 B` of idle RAM** until instantiated at boot from Non-Volatile Storage (`NVS`). Meanwhile, `esptool-js` over WebSerial can synthesize a `20 KB` `nvs.bin` image in `< 1 ms` of client-side TypeScript for first-boot readiness and later edit those exact same NVS keys live in `< 100 ms`.
2. **Single Source of Truth (`NVS` at `0x9000`) vs Post-Binary Trailer Patching**:
   - ExpressLRS appends a `2,704 B` JSON trailer past the ESP32 SHA-256 digest using a random `flash-discriminator` because hundreds of third-party vendor boards require distinct GPIO maps inside a single OTA file. On controlled **R2Mote** hardware, maintaining both a binary trailer and runtime storage creates override ambiguity during OTA updates, whereas keeping all user options exclusively in `NVS` (`0x9000`) guarantees that firmware-only updates (`eraseAll: false` on USB or `Update.write` on OTA) never clobber paired gamepads or field settings.
3. **Convention-Safe RF Binding & OTA Entry vs Unattended Auto-Wi-Fi Timers**:
   - Stock ExpressLRS enables Wi-Fi automatically after `60 s` without RF link (`AUTO_WIFI_ON_INTERVAL`). At a convention, powering off **R2Mote Lite** during a static droid display or break while the droid stays powered must **never** open an access point or interrupt passive RF listening. Furthermore, firmware updates happen at the pit table with the droid's access door open rather than mid-crowd, making remote over-the-air Wi-Fi trigger commands unnecessary complexity.
   - Primary-source inspection of Stock ExpressLRS v4 (`TXModuleEndpoint.cpp` and `RXEndpoint.cpp`) confirms that **both** `Internal RX_AS_TX` and `RX` builds natively execute `EnterBindingModeSafely()` upon receiving the standard 9-byte CRSF command `CRSF_FRAMETYPE_COMMAND (0x32) -> CRSF_COMMAND_SUBCMD_RX (0x10) -> CRSF_COMMAND_SUBCMD_RX_BIND (0x01)` over their 2-wire UART—eliminating mandatory Binding Phrases in favor of console-style button pairing.
4. **First-Time Stock ExpressLRS v4 Sub-Module Provisioning**:
   - Commercial 2.4 GHz ELRS nano-receivers ship from factories with stock receiver firmware (often ELRS v3.x with `60 s` auto-Wi-Fi active), whereas **R2Mote Lite** requires one-time flashing to **ELRS v4 `Internal RX_AS_TX`** (and **R2Mote RX** requires **ELRS v4 `RX`** with `wifi-on-interval = -1`), plus an escape hatch for builders using non-BOM receivers.

## Decision

1. **Zero-Backend Static `R2Mote Web Flasher` + Live Configurator PWA**:
   - Host **R2Mote Web Flasher** as a **100% static Progressive Web App (PWA)** on **GitHub Pages** backed by pre-built **GitHub Releases** artifacts (`$0/month`, zero server maintenance on Baphomet, full offline convention caching on desktop Chrome/Edge and Android Chrome).
   - Provide two unified tabs sharing one TypeScript schema:
     1. **Install & Update (USB `esptool-js`)**: Multi-offset WebSerial flashing (`bootloader.bin`, `partitions.bin`, `boot_app0.bin` at `0xE000`, `firmware.bin` at `0x10000`). **"Clean Install"** synthesizes and flashes a `20 KB` `nvs.bin` (`0x9000`) from selected builder options so the board works on first boot; **"Update Firmware Only"** omits `0x9000` (`eraseAll: false`) to preserve existing NVS settings and **Convention Lock** MAC bonds.
     2. **Live Configure & Diagnostics (WebSerial USB + Wi-Fi HTTP/WebSocket)**: Reads and mutates NVS parameters in `< 100 ms` without reflashing, provides real-time gamepad stick/button/rumble and droid bus diagnostics, and supports `.json` profile export/import.

2. **Compile-Time CI Matrix vs Runtime `NVS` Split (`0x9000` Single Source of Truth)**:
   - **Compile-Time CI Targets (Minimal Matrix)**: Restrict separate `.bin` builds to incompatible **(MCU Target × Board Role × Flash Size)** tuples—specifically **R2Mote Lite** (`ESP32` with Bluepad32 `BR/EDR` + `BLE` compiled together, plus optional `-DR2MOTE_ENABLE_RUMBLE=0` build flag for source builders per [ADR 0002](./0002-r2mote-lite-esp32-optional-max3421e-and-dual-1s-power.md)) and **R2Mote RX** (Bluetooth stack omitted entirely, saving `~350 KB` Flash / `~65 KB` DRAM and guaranteeing zero stray Bluetooth radio inside the droid).
   - **Runtime `NVS` Parameters (`r2mote` namespace, Zero Binary Trailer Patching)**: Store all builder customizations exclusively in `NVS` (`0 B` idle RAM for disabled peripherals):
     - Optional display driver (`None`, `I2C OLED`, `SPI TFT`), geometry, rotation, and brightness;
     - **R2Mote RX** active bus outputs (`CAN / TWAI`, raw `UART`, hardware-inverted `SBUS`, optional `PWM` channels) and failsafe behavior;
     - Gamepad axis deadzones, invert flags, button-chord mapping, and **Controller Rumble** mode (`Off`, `Alerts Only`, `Alerts + FX Ack`);
     - **Droid Telemetry** sound/FX human-readable lookup tables (with overflow assets stored on `LittleFS` when needed) and **Maintenance Mode** WPA2 credentials.

3. **8 MB Standard Dual-OTA Partition Layout (`4 MB` Secondary Compatibility Target) & Anti-Brick Rollback**:
   - Standardize Stage 1 and Stage 2 hardware BOMs on **`8 MB` Flash (`N8`, e.g. `ESP32-WROOM-32E-N8` / `ESP32-S3-WROOM-1-N8`)** using `default_8MB.csv` (`20 KB` `nvs` at `0x9000`, `8 KB` `otadata` at `0xE000`, `2 × 3,264 KB` dual-OTA slots `ota_0`/`ota_1`, `1,536 KB` `LittleFS`, `64 KB` `coredump`).
   - Publish a secondary CI compatibility artifact built against `4 MB` `min_spiffs.csv` (`2 × 1,920 KB` dual-OTA slots, `128 KB` `LittleFS`) so builders prototyping Stage 1 with spare `4 MB` DevKits can flash without custom builds.
   - Compile custom bootloaders with **`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`**: newly flashed OTA slots boot in `ESP_OTA_IMG_PENDING_VERIFY` and call `esp_ota_mark_app_valid_cancel_rollback()` only after NVS, UART CRSF, and primary bus self-tests pass; otherwise the bootloader automatically reverts to the previous working slot.
   - Embed a target magic sentinel (`¾ïÊþ` + `R2MOTE_LITE` / `R2MOTE_RX`) verified on the fly during HTTP `POST /update` streaming so uploading a TX image to an RX board (or vice versa) aborts prior to `Update.end()`.

4. **Physical `BIND / WIFI` Button Workflow (Zero Auto-Wi-Fi, Zero Remote Wi-Fi Trigger)**:
   - Expose a dedicated physical **`BIND / WIFI`** tactile button on both **R2Mote Lite** (distinct from the `3 s` Bluetooth `PAIR` button in [ADR 0002](./0002-r2mote-lite-esp32-optional-max3421e-and-dual-1s-power.md)) and **R2Mote RX**:
     - **Short Press (`< 1 s`, only honored when disarmed / no active driving link)**: Host ESP32 transmits the native CRSF bind frame (`0x32` / `0x10` / `0x01` `CRSF_COMMAND_SUBCMD_RX_BIND`) at `420,000` baud to its attached ExpressLRS v4 sub-module, triggering traditional over-the-air UID binding (`Persistent` storage) with zero Binding Phrase required. Ignored whenever an active driving session is armed/connected to prevent accidental convention unbinding.
     - **Long Hold (`5 s`, while disarmed)**: Enters **Maintenance Mode**—**R2Mote RX** locks all droid outputs in **Failsafe**, **R2Mote Lite** suspends Bluetooth/RF bridge tasks (avoiding ESP32 `C1` Wi-Fi + BT coexistence instability and 2.4 GHz self-interference), and the host ESP32 starts its WPA2 SoftAP / configured STA WebUI (`r2mote-lite.local` / `r2mote-rx.local` or `10.0.0.1`) for OTA updates and configuration, auto-exiting after `5 minutes` with no connected HTTP/WebSocket client.
   - Disable ExpressLRS automatic unbound Wi-Fi (`wifi-on-interval = -1`) and omit over-the-air remote Wi-Fi trigger commands: convention breaks with **R2Mote Lite** powered off never open an access point, and pit-stop RX updates simply use the physical `5 s` hold behind the droid's access door.

5. **Guided + Custom `.bin` ELRS Sub-Module Provisioning via USB Serial Passthrough**:
   - On every boot, host firmware verifies and enforces required Stock ExpressLRS v4 link parameters (`333Hz Full`, `Full Res 12ch Mixed`, `100 mW` Dynamic Power on Lite) over CRSF UART.
   - Include a **"Prepare / Update Radio Sub-Module"** wizard inside **R2Mote Web Flasher** driven by a transparent **USB-to-ELRS Serial Passthrough** mode on the host ESP32 (issuing CRSF `'b','l'` reboot-to-bootloader over the `420,000` baud UART so `esptool-js` talks directly to the ESP8285/ESP32-C3/ESP32 ELRS sub-module through the board's single USB-C port with zero FTDI adapter):
     - **Guided Standard Mode**: One-click flashing of CI-bundled, pre-configured Stock ExpressLRS v4 binaries (`Internal RX_AS_TX` for **R2Mote Lite**, `RX` for **R2Mote RX**, pre-patched with `EU_CE_2400` and `wifi-on-interval: -1`) for the official recommended BOM modules (e.g. `RadioMaster RP1`, `RadioMaster RP3 V2`, `RadioMaster XR1`).
     - **Advanced Custom `.bin` Mode**: File-upload input allowing experienced builders to supply **any custom `.bin` firmware** (e.g. generated from the official ExpressLRS Web Flasher for an unlisted 2.4 GHz ESP-based receiver) and flash it through the exact same USB-C passthrough bridge.

## Consequences

- **Positive**: Zero server cost or maintenance; instant `< 1 s` USB flashing and `< 100 ms` live NVS tuning; offline convention readiness; console-simple one-press RF binding without typing Binding Phrases; zero unexpected Wi-Fi hotspots during convention pauses; unbrickable dual-OTA with automatic bootloader rollback; guided 1-cable setup for R2 Builders plus full custom `.bin` freedom for power users.
- **Negative / Trade-offs**: Updating **R2Mote RX** firmware over Wi-Fi requires opening the droid's access panel at the workbench/pit table to hold `BIND / WIFI` for `5 s` (accepted intentionally for simplicity and convention RF hygiene); browser `esptool-js` radio passthrough natively targets `ESP8285`/`ESP32-C3`/`ESP32`-based ELRS 2.4 GHz modules (covering virtually all modern 2.4 GHz nano-receivers; legacy STM32 receivers remain unsupported by the guided browser flasher).
