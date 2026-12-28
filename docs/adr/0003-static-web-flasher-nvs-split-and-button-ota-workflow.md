# ADR 0003: Zero-Backend R2Mote Web Flasher, NVS Runtime Configuration, and Physical Button Bind/OTA Workflow

- **Status**: Accepted (Amended 2026-12-28 following primary-source ExpressLRS bootloader, ESP32 DRAM, and DevKit Flash audit)
- **Date**: 2026-12-27
- **Deciders**: Romain Prevot
- **Context Ticket**: [Select R2Mote Web Flasher, OTA workflow, and compile-flag vs runtime NVS split](https://github.com/GhostAutomation/R2Mote/issues/8)
- **Research Basis**: [Research: Browser Web Flasher, OTA, and dynamic compile-flag vs runtime configuration](https://github.com/GhostAutomation/R2Mote/issues/4)

## Context

Following the selection of Stock ExpressLRS v4 over `420,000` baud CRSF UART ([ADR 0001](./0001-24ghz-stock-elrs-v4-full-res-and-crsf-telemetry.md)) and the Classic `ESP32` (`ESP32-WROOM-32E`) host architecture for **R2Mote Lite** ([ADR 0002](./0002-r2mote-lite-esp32-optional-max3421e-and-dual-1s-power.md)), **R2Mote** needs a cohesive flashing, configuration, radio-binding, and firmware-update workflow accessible to R2 Builders who have no prior FPV drone or PlatformIO toolchain experience.

Five engineering and primary-source constraints had to be settled:

1. **Static Browser Synthesis vs Self-Hosted Cloud Build**:
   - On-demand Cloud Build servers (Betaflight / ESPHome style) require `2–4 vCPU` and `2–4 GB RAM` per worker, incur `60–180 s` cold ESP32 compile times, fail offline at conventions, and introduce `-D` build-hook attack surfaces.
   - On ESP32, linking all display drivers (`U8g2` I2C OLED + `LovyanGFX` SPI TFT) and all **R2Mote RX** output drivers (`TWAI` CAN + GPIO-inverted `SBUS`/`UART` + `LEDC` PWM) into a single firmware adds `< 125 KB` of Flash and consumes **`0 B` of idle RAM** until instantiated at boot from Non-Volatile Storage (`NVS`). Meanwhile, `esptool-js` over WebSerial can synthesize a `20 KB` `nvs.bin` image in `< 1 ms` of client-side TypeScript for first-boot readiness and later edit those exact same NVS keys live in `< 100 ms`.
2. **Single Source of Truth (`NVS` at `0x9000`) vs Post-Binary Trailer Patching**:
   - Maintaining both an ExpressLRS-style post-digest JSON trailer and runtime storage creates override ambiguity during OTA updates, whereas keeping all user options exclusively in `NVS` (`0x9000`) guarantees that firmware-only updates (`eraseAll: false` on USB or `Update.write` on OTA) never clobber paired gamepads or field settings.
3. **Classic `ESP32` DRAM Ceiling (`BTDM` + `Wi-Fi` Coexistence) & Convention RF Hygiene**:
   - On Classic `ESP32` without PSRAM (`WROVER` PSRAM is banned because it occupies `GPIO16`/`GPIO17` needed by ELRS), `dram0_0_seg` heap cannot safely host `BTDM` (`BT Classic + BLE` ≈ `64 KB` reserved) + `BTstack` simultaneously alongside `esp_wifi` + an HTTP/WebSocket OTA server without risking `ESP_ERR_NO_MEM` heap exhaustion.
   - Furthermore, Stock ExpressLRS enables Wi-Fi automatically after `60 s` without RF link (`AUTO_WIFI_ON_INTERVAL`). At a convention, powering off **R2Mote Lite** during a static droid display or break while the droid stays powered must **never** open an access point or interrupt passive RF listening.
   - Primary-source inspection of Stock ExpressLRS v4 (`TXModuleEndpoint.cpp` and `RXEndpoint.cpp`) confirms that **both** `Internal RX_AS_TX` and `RX` builds natively execute `EnterBindingModeSafely()` upon receiving the standard 9-byte CRSF command `CRSF_FRAMETYPE_COMMAND (0x32) -> CRSF_COMMAND_SUBCMD_RX (0x10) -> CRSF_COMMAND_SUBCMD_RX_BIND (0x01)` over their 2-wire UART.
4. **ExpressLRS `'b','l'` Serial Bootloader Scope (`TARGET_RX` vs `TARGET_TX`)**:
   - Primary-source inspection of ExpressLRS (`RXEndpoint.cpp`, `rx_main.cpp`, `TXModuleEndpoint.cpp`, `devSerialUpdate.cpp`) revealed an asymmetric bootloader constraint: the CRSF `'b','l'` UART reboot-to-bootloader handler (`reset_into_bootloader()`) is compiled **only under `#if defined(TARGET_RX)`** and is **absent** in `TARGET_TX` (`Internal RX_AS_TX`). Thus `'b','l'` USB passthrough works once on a factory-fresh RX module being converted to `Internal RX_AS_TX` on **R2Mote Lite** (and on every update for **R2Mote RX**), whereas subsequent updates of an already-flashed `Internal RX_AS_TX` module on **R2Mote Lite** must trigger ELRS Wi-Fi update mode over CRSF `PARAMETER_WRITE` (or use an optional `BOOT` jumper pad).
5. **Stage 1 `4 MB` DevKit Reality vs Stage 2 `8 MB` PCBA**:
   - Genuine Espressif `ESP32-DevKitC-32E` and standard 38-pin USB-C `WROOM-32` DevKits carry **`4 MB` Flash** (`min_spiffs.csv` still provides `2 × 1.875 MB` dual-OTA slots + `128 KB` `LittleFS`, comfortably fitting `~1.35 MB` firmware + `< 16 KB` JSON assets), whereas bare SMD `ESP32-WROOM-32E-N8` (`8 MB` Flash) is targeted at Stage 2 JLCPCB PCBA.

## Decision

1. **Zero-Backend Static `R2Mote Web Flasher` + Live Configurator PWA (Phased in 2 Tiers)**:
   - Host **R2Mote Web Flasher** as a **100% static Progressive Web App (PWA)** on **GitHub Pages** backed by pre-built **GitHub Releases** artifacts (`$0/month`, zero server maintenance, full offline convention caching on desktop Chrome/Edge and Android Chrome).
   - Provide two unified tabs sharing one TypeScript schema:
     1. **Install & Update (USB `esptool-js`, Tier 1 MVP)**: Multi-offset WebSerial flashing (`bootloader.bin`, `partitions.bin`, `boot_app0.bin` at `0xE000`, `firmware.bin` at `0x10000`). **"Clean Install"** synthesizes and flashes a `20 KB` `nvs.bin` (`0x9000`) from selected builder options so the board works on first boot; **"Update Firmware Only"** omits `0x9000` (`eraseAll: false`) to preserve existing NVS settings and **Convention Lock** MAC bonds.
     2. **Live Configure & Diagnostics (WebSerial USB + Wi-Fi HTTP/WebSocket)**:
        - **Tier 1 MVP**: Live NVS parameter read/write (`< 100 ms`), CAN bitrate/failsafe settings, per-category **Controller Rumble** toggles, real-time gamepad/ELRS/CAN diagnostics, and `.json` profile export/import.
        - **Tier 2 Extension**: WYSIWYG drag-and-drop multi-page **OSD Layout** editor (`display_layout.json`) and human-readable `fx.json` / `sounds.json` lookup table editor ([ADR 0005](./0005-crsf-0x80-droid-telemetry-schema-lookup-and-osd-editor.md)).

2. **Compile-Time CI Matrix vs Runtime `NVS` Split (`0x9000` Single Source of Truth)**:
   - **Compile-Time CI Targets (Minimal Matrix)**: Restrict separate `.bin` builds to **(Board Role × Flash Size)**—specifically **R2Mote Lite** (`ESP32` with Bluepad32 `BR/EDR` + `BLE`, optional `-DR2MOTE_ENABLE_RUMBLE=0` flag for source builders) and **R2Mote RX** (Bluetooth stack omitted entirely, saving `~350 KB` Flash / `~65 KB` DRAM and guaranteeing zero stray Bluetooth radio inside the droid).
   - **Runtime `NVS` Parameters (`r2mote` namespace, Zero Binary Trailer Patching)**: Store all builder customizations exclusively in `NVS` (`0 B` idle RAM for disabled peripherals):
     - Optional display driver (`None`, `I2C OLED`, `SPI TFT`), geometry, rotation, and brightness;
     - **R2Mote RX** active bus outputs (`CAN / TWAI` in Tier 1; **R2Mote Framed UART**, inverted `SBUS`, `IBUS`, `CRSF Passthrough`, and `4× PWM` in Tier 2) and failsafe presets;
     - Gamepad axis deadzones, invert flags, and per-category **Controller Rumble** toggles;
     - **Maintenance Mode** WPA2 credentials (with JSON lookup and OSD layout files stored on `LittleFS`).

3. **`4 MB` Stage 1 Primary Dual-OTA Layout (`8 MB` Stage 2 PCBA Target) & Anti-Brick Rollback**:
   - **Stage 1 Primary Build (`4 MB` Flash, `min_spiffs.csv`)**: `20 KB` `nvs` at `0x9000`, `8 KB` `otadata` at `0xE000`, `2 × 1,920 KB` (`1.875 MB`) dual-OTA slots (`ota_0`/`ota_1`), and `128 KB` `LittleFS`—working out-of-the-box on standard `4 MB` 38-pin `ESP32-WROOM-32` USB-C clones and genuine `ESP32-DevKitC-32E` boards.
   - **Stage 2 PCBA Build (`8 MB` Flash, `default_8MB.csv`)**: Published alongside `4 MB` in CI for Stage 2 bare SMD `ESP32-WROOM-32E-N8` boards (`2 × 3,264 KB` dual-OTA slots + `1,536 KB` `LittleFS` + `64 KB` `coredump`).
   - Compile custom bootloaders with **`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`**: newly flashed OTA slots boot in `ESP_OTA_IMG_PENDING_VERIFY` and call `esp_ota_mark_app_valid_cancel_rollback()` only after NVS, UART CRSF, and primary bus self-tests pass.
   - Embed a target magic sentinel (`0xBEEFCAFE` + `R2MOTE_LITE` / `R2MOTE_RX`) verified on the fly during HTTP `POST /update` streaming so uploading a TX image to an RX board (or vice versa) aborts prior to `Update.end()`.

4. **Physical `BIND / WIFI` Button & `< 300 ms` `RTC_NOINIT_ATTR` Reboot Split for `Maintenance Mode`**:
   - Expose a dedicated physical **`BIND / WIFI`** tactile button on both **R2Mote Lite** and **R2Mote RX**:
     - **Short Press (`< 1 s`, only honored when disarmed / no active driving link)**: Host ESP32 transmits the native 9-byte CRSF bind frame (`0x32` / `0x10` / `0x01` `CRSF_COMMAND_SUBCMD_RX_BIND`) at `420,000` baud to its attached ExpressLRS v4 sub-module, triggering traditional over-the-air UID binding with zero Binding Phrase required.
     - **Long Hold (`5 s`, while disarmed) -> Fast Reboot into `Maintenance Mode`**:
       - To guarantee **100% DRAM headroom and zero Bluetooth/Wi-Fi coexistence crashes** on Classic `ESP32`, holding `BIND / WIFI` for `5 s` writes a magic token into `RTC_NOINIT_ATTR` RAM and executes **`esp_restart()` (`< 300 ms` warm reboot)**.
       - On boot, when the RTC token is set, firmware enters a dedicated **Maintenance Mode** startup path that **skips `BTDM`/Bluepad32 initialization completely**, locks **R2Mote RX** outputs in safe **Failsafe** (`CAN` recessive / `failsafe = 1`, `PWM` pulled low), and starts only `NVS`, `LittleFS`, `UART1` (ELRS management), and the WPA2 SoftAP / STA WebUI (`r2mote-lite.local` / `r2mote-rx.local` or `10.0.0.1`).
       - After `5 minutes` with no connected HTTP/WebSocket client (or upon clicking "Exit & Reboot" / pressing `BIND / WIFI`), firmware clears the RTC token and warm-reboots cleanly into normal driving mode.
   - Disable ExpressLRS automatic unbound Wi-Fi (`wifi-on-interval = -1`) and omit over-the-air remote Wi-Fi trigger commands.

5. **ELRS v4 Sub-Module Provisioning & Subsequent Update Workflow**:
   - On every normal boot, host firmware verifies and enforces required Stock ExpressLRS v4 link parameters (`333Hz Full`, `Full Res 12ch Mixed`, `Telem Ratio` `1:4` or `1:8`, and `100 mW` Dynamic Power on Lite) over CRSF UART.
   - Inside **R2Mote Web Flasher**, provide a **"Prepare / Update Radio Sub-Module"** wizard accounting for ExpressLRS's `TARGET_RX`-only `'b','l'` bootloader rule:
     - **Initial Provisioning on `R2Mote Lite` & All Updates on `R2Mote RX` (USB Serial Passthrough)**: Host ESP32 enters transparent `420,000` baud USB-to-UART passthrough and sends CRSF `'b','l'` so `esptool-js` flashes pre-bundled Stock ExpressLRS v4 binaries (`XR1` or `RP3 V2` `Internal RX_AS_TX` `100 mW` for **R2Mote Lite**; `XR1`, `RP3 V2`, `RP1`, or `RP2` `RX` for **R2Mote RX**, pre-configured with `EU_CE_2400` and `wifi-on-interval = -1`) or an Advanced Custom `.bin` upload over the board's single USB cable.
     - **Subsequent Radio Updates on `R2Mote Lite` (Already Flashed to `Internal RX_AS_TX`)**: Expose an **"Start ELRS Radio Wi-Fi Update"** action in **R2Mote Web Flasher** / **Maintenance Mode** that sends the native CRSF `PARAMETER_WRITE` (`0x2D` to `0xEE`) Wi-Fi trigger to the `Internal RX_AS_TX` module so the builder can upload a new `.bin` to `ExpressLRS TX` Wi-Fi (`10.0.0.1`), complemented by an unpopulated `JP_ELRS_BOOT` jumper pad on the **R2Mote Lite Carrier Board** ([ADR 0007](./0007-stage1-carrier-board-pinout-power-bom-and-pcb-layout.md)) for wired bootloader recovery if ever needed.

## Consequences

- **Positive**: Zero server cost or maintenance; works immediately on widely available `4 MB` 38-pin DevKits in Stage 1 while scaling cleanly to `8 MB` `N8` in Stage 2; zero Classic `ESP32` DRAM exhaustion thanks to the `< 300 ms` `RTC_NOINIT_ATTR` reboot split; console-simple one-press RF binding without Binding Phrases; zero unexpected Wi-Fi hotspots during convention pauses; honest, non-dead-end ELRS update workflows on both RX and `Internal RX_AS_TX` roles.
- **Negative / Trade-offs**: Entering or leaving **Maintenance Mode** performs a brief `< 300 ms` warm reboot (imperceptible at a pit table and only permitted while disarmed); updating an already-provisioned `Internal RX_AS_TX` radio sub-module on **R2Mote Lite** uses ELRS's built-in Wi-Fi portal (triggered in one click from WebSerial/Maintenance Mode) unless the `JP_ELRS_BOOT` jumper pad is bridged.
