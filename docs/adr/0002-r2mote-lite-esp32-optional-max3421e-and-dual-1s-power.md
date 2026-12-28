# ADR 0002: R2Mote Lite Classic ESP32 MCU, Optional Plug-In MAX3421E USB Host, 1S Power, and Haptic Vocabulary

- **Status**: Accepted (Amended 2026-12-28 by [ADR 0006](./0006-r2mote-droid-client-library-and-c2b5-can-integration.md), [ADR 0007](./0007-stage1-carrier-board-pinout-power-bom-and-pcb-layout.md), and primary-source Bluepad32 / `tusb_xinput` audit)
- **Date**: 2026-12-27
- **Deciders**: Romain Prevot
- **Context Ticket**: [Select R2Mote Lite MCU, controller connectivity modes, rumble alerts, and enclosure form factor](https://github.com/GhostAutomation/R2Mote/issues/6)
- **Research Basis**: [Research: ESP32 gamepad input stacks (BLE, BT Classic, Rumble, and Wired USB Host)](https://github.com/GhostAutomation/R2Mote/issues/3), [Research: Browser Web Flasher, OTA, and dynamic compile-flag vs runtime configuration](https://github.com/GhostAutomation/R2Mote/issues/4)

## Context

**R2Mote Lite** must bridge off-the-shelf console controllers across the R2 Builders community (modern Xbox Series/One BLE, legacy Xbox One `1708` Bluetooth Classic, Sony PS5 DualSense, Sony PS4 DualShock 4, and optional wired USB / Xbox 360 wireless receiver fallback) to the 2.4 GHz Stock ExpressLRS `Internal RX_AS_TX` radio settled in [ADR 0001](./0001-24ghz-stock-elrs-v4-full-res-and-crsf-telemetry.md) for 8+ hours in crowded convention halls.

Four architectural and primary-source constraints had to be resolved:

1. **Espressif Silicon Split (`BR/EDR` vs `USB OTG`), `WROVER` PSRAM Pin Conflict, and Short-Range BLE Margin**:
   - Although C2B5 uses `ESP32-S3`, `ESP32-S3` physically omits Bluetooth Classic (`BR/EDR`) silicon and therefore cannot connect wirelessly to **PS5 DualSense**, **PS4 DualShock 4**, or pre-2021 **Xbox One S (`1708`)** controllers (which expose no BLE HOGP service).
   - Comparing official Espressif RF specifications on `1 Mbps` BLE (used by Xbox BLE HOGP), `ESP32-S3` (`-97.5 dBm` RX sensitivity) holds a `3.5 dB` sensitivity edge over Classic `ESP32` (`ESP32-D0WD-V3` / `ESP32-WROOM-32E`, `-94 dBm` RX sensitivity, up to `+9 dBm` TX), with identical `7.5–11.25 ms` connection intervals (`MODEM_SLEEP=n`). While C2B5 suffered BLE dropouts at `5–10 m` through human crowds (`85–105 dB` attenuation), placing **R2Mote Lite** in a pocket or on a belt `40–60 cm` from the operator's hands (`~44 dB` path loss, zero body shadowing) yields `~-40 to -45 dBm` RSSI—providing **`~50 dB` of fade margin** above Classic `ESP32`'s `-94 dBm` threshold.
   - In Espressif's distributor catalog, standard `38-pin` `ESP32-WROOM-32E` DevKits (`ESP32-DevKitC-32E` and USB-C `WROOM-32` clones) ship with **`4 MB` Flash**, whereas stocked `8 MB` official DevKits (`ESP32-DevKitC-VE`) use `ESP32-WROVER-E` PSRAM wired internally to **`GPIO16` and `GPIO17`**, which conflicts with the `UART1` ELRS CRSF pins ([ADR 0007](./0007-stage1-carrier-board-pinout-power-bom-and-pcb-layout.md)).
2. **Bluepad32 BLE Central vs BR/EDR Reconnection Asymmetric Behavior**:
   - Primary-source audit of `ricardoquesada/bluepad32` (`uni_bt.c`, `uni_bt_le.c`, `uni_bt_allowlist.c`) revealed that `uni_bt_enable_new_connections_safe(false)` is deprecated and invokes `gap_stop_scan()`. While PS4/PS5 (`BR/EDR`) controllers page the ESP32's MAC directly, **Xbox BLE controllers act as BLE peripherals** that advertise on power-up and require the ESP32 central to actively scan in order to reconnect.
3. **Wireless-First BOM Simplicity vs Optional Wired / Xbox 360 Receiver Support (`tusb_xinput` Audit)**:
   - Wired USB fallback and the **Xbox 360 USB Wireless Gaming Receiver (`045e:0719`)** require Full-Speed USB Host support (`MAX3421E` + `Ryzee119/tusb_xinput` class `0xFF` + `tuh_hid`). Auditing `Ryzee119/tusb_xinput` (`xinput_host.c`) surfaced two upstream bugs: a logical-AND typo `if (rdata[22] && 0x01)` (triggering phantom `Share` presses whenever byte 22 is non-zero) and a blocking `wait_for_tx_complete()` call inside `xinputh_xfer_cb`.
4. **All-Day Convention Power, Single-Cell Safety, and Discreet Operator Feedback**:
   - Wireless operation (`ESP32` `BTDM` + ELRS `Dynamic Power` `10–100 mW` + optional OLED) draws `~180–220 mA` at `3.7 V`, rising to `~850–950 mA` at the cell if an optional USB Host port charges a depleted PS5 DualSense (`5 V @ 500 mA`). Populating two battery connectors in parallel (`18650` + `JST-PH` LiPo, where AliExpress vs Adafruit `JST-PH` leads also carry opposite polarities) risks cross-battery currents if both are ever plugged in simultaneously.

## Decision

1. **Base MCU (`ESP32-WROOM-32E`, `4 MB` Stage 1 DevKit -> `8 MB` `N8` Stage 2 PCBA, `WROVER` Banned)**:
   - Standardize **R2Mote Lite** on the dual-core **Classic `ESP32` (`ESP32-WROOM-32E` / `WROOM-32`, No PSRAM)**:
     - **Stage 1 Carrier Board (Tier 1 MVP)**: Targets **`4 MB` Flash (`min_spiffs.csv`, `2 × 1.875 MB` dual-OTA slots)** on `25.40 mm` (`1.0"`) 38-pin USB-C `WROOM-32` DevKit clones or genuine Micro-USB `ESP32-DevKitC-32E` (**strictly banning `WROVER` / `ESP32-DevKitC-VE` modules** to keep `GPIO16`/`GPIO17` free for ELRS).
     - **Stage 2 JLCPCB PCBA**: Upgrades directly to bare SMD **`ESP32-WROOM-32E-N8` (`8 MB` Flash, `default_8MB.csv`)**, maintaining 100% ESP-IDF/PlatformIO, `esptool-js`, and `nvs.bin` homogeneity with **R2Mote RX**.
   - Run **Bluepad32 (`BTstack` compiling both `BR/EDR` and `BLE` in one binary)** pinned to `CPU0` (`CONFIG_BTDM_CTRL_MODEM_SLEEP=n`), applying two targeted patches: (a) enabling BTstack's GATT Battery Service client (`0x180F` / `0x2A19`) so BLE Xbox controllers report `0–100%` battery on `CH9`, and (b) preserving `ctl->battery` across `uni_hid_parser_xboxone_init_report()` on legacy `BR/EDR` Xbox One controllers.
   - Pin the `420,000` baud ELRS CRSF UART task (`CONFIG_UART_ISR_IN_IRAM=y`), optional SPI USB Host task, and optional display task to `CPU1`.
   - Place the `ESP32-WROOM-32E` PCB antenna at the opposite board edge and orthogonal to the 2.4 GHz ELRS antenna (`~60 mm` separation on the `90 × 60 mm` Stage 1 PCB per [ADR 0007](./0007-stage1-carrier-board-pinout-power-bom-and-pcb-layout.md)), keeping Bluetooth TX power moderate (`0` to `+3 dBm`) alongside ELRS `Dynamic Power` to avoid mutual 2.4 GHz front-end desensitization.

2. **Modular Plug-In USB Host Option (`MAX3421E` / `HW-244` — Tier 1 Copper Footprint, Tier 2 Patched Firmware)**:
   - Keep the base **R2Mote Lite** unit to **a single USB port** (the DevKit port used for `1S` charging, `esptool-js` Web Flashing, and live WebSerial configuration), with **no USB Host IC or USB-A socket required for wireless builds**.
   - Route the unpopulated `2.54 mm` header footprint on the Stage 1 **Carrier Board** from Day 1 (`3.3 V` SPI + `INT` + `RST` + `750 mA` `PPTC`-protected `5 V VBUS` backed by a `Pololu U3V40F5` synchronous boost per [ADR 0007](./0007-stage1-carrier-board-pinout-power-bom-and-pcb-layout.md)) accepting an off-the-shelf **Mini USB Host Shield 2.0 (`HW-244` / `MAX3421E`)** carrying female **USB-A** (with its factory `3.3 V VBUS` jumper trace cut).
   - Deliver the `MAX3421E` firmware driver in **Tier 2**: auto-detect `MAX3421E` over SPI at boot (`0 B` idle RAM when absent) and vendor `Ryzee119/tusb_xinput` (`xinput_host.c`) directly into the repository with two mandatory patches:
     1. Replace `if (rdata[22] && 0x01)` with `if ((xferred_bytes > 22) && (rdata[22] & 0x01))` to eliminate false Xbox Series `Share` button clicks;
     2. Replace recursive `wait_for_tx_complete()` calls inside `xinputh_xfer_cb` with a non-blocking GIP/XInput init state machine on `CPU1`.

3. **Native Allowlist `Convention Lock` (Preserving Xbox BLE Reconnect) & Automatic USB Priority**:
   - Enforce **Convention Lock** by default using Bluepad32's **native MAC allowlist (`uni_bt_allowlist_add_addr()` + `uni_bt_allowlist_set_enabled(true)`)** rather than deprecated `uni_bt_enable_new_connections_safe(false)`:
     - While **unconnected**, BLE and `BR/EDR` scanning/page-scan remain active so the single allowlisted controller stored in `NVS` (including BLE-peripheral Xbox Series/One controllers) reconnects automatically after power-on or sleep, while every non-allowlisted convention controller MAC is rejected immediately without NVS writes.
     - As soon as the allowlisted controller **connects**, call `uni_bt_stop_scanning_safe()` to free 100% of the 2.4 GHz radio duty cycle during active driving, automatically resuming allowlisted scan only if the controller disconnects.
   - Include a dedicated physical **`PAIR`** button on **R2Mote Lite**: holding `PAIR` for `3 s` while disarmed temporarily disables the allowlist for a `30 s` exclusive pairing window, saves the newly connected controller's `bd_addr_t` to `NVS`, and re-locks the allowlist.
   - Whenever an active gamepad or Xbox 360 wireless receiver is detected on the optional `MAX3421E` USB-A port (Tier 2), wired/dongle USB input automatically overrides Bluetooth without rebooting.

4. **Pocket / Belt PETG Enclosure & Single-Populated `1S` Hot-Swap Battery Bay**:
   - Package **R2Mote Lite** in a **pocket / belt-clip PETG enclosure** (with an optional mechanical rail/adapter for controller-clip mounting) featuring a **quick-release rear snap battery hatch**.
   - Provide footprints in the rear battery bay for **both** a through-hole **`18650` cell holder** (`3,000–3,500 mAh`) and a 2-pin **`JST-PH 2.0 mm` connector** (`2,500–3,000 mAh` flat `1S` LiPo pouch), **mandating that builders populate ONLY ONE of the two battery connectors per board** (preventing dual-battery cross-discharge and requiring explicit `+`/`-` lead polarity verification on `JST-PH` pouches before plug-in), backed by true P-MOSFET + Schottky **Load-Sharing** (`EXT_5V` isolating the charger/cell under USB power per [ADR 0007](./0007-stage1-carrier-board-pinout-power-bom-and-pcb-layout.md)) and an ADC battery divider.

5. **Zero Onboard Buzzer & Per-Category Configurable `Controller Rumble` Vocabulary** *(Amended 2026-12-28 per [ADR 0006](./0006-r2mote-droid-client-library-and-c2b5-can-integration.md))*:
   - Omit any piezo buzzer or local vibration motor from the **R2Mote Lite** PCB.
   - Gate **Controller Rumble** behind **both a compile-time flag (`-DR2MOTE_ENABLE_RUMBLE=0/1`) and per-category NVS toggles in `R2Mote Web Flasher`** (so every category—**including vital safety/system alerts**—can be individually enabled or disabled at flash or runtime alongside a master rumble switch), throttled to `<= 10 Hz` on `CPU1`:
     1. **Link Ready** (Gamepad + ELRS bound, NVS-toggleable): `1 × 150 ms` crisp `Weak` pulse.
     2. **RF Link Loss (`Failsafe`)** (NVS-toggleable): `3 × 120 ms` rapid `Weak` pulses (repeating every `5 s` until reconnected).
     3. **Droid Battery / CAN Bus Alarm** (via CRSF `0x80` **Droid Telemetry**, NVS-toggleable): `2 × 400 ms` heavy `Strong` rumbles (`3 × 400 ms` when critical).
     4. **Operator Battery Pre-Warning (`< 25%` and `20%` gamepad or `R2Mote Lite` cell, ahead of ~15–20% controller motor cutoff, NVS-toggleable)**: `Strong 200 ms -> Weak 200 ms` left-to-right sweep.
     5. **Explicit Droid-Initiated Notifications (`rx.notify`, NVS-toggleable)**: **Zero automatic rumble** is ever triggered by sound (`0x5204`) or FX (`0x5205` `fxSeq`) telemetry changes (which are strictly visual on the **OSD Layout**). Instead, the droid brain explicitly triggers haptic notifications (`ShortTick` `1 × 50 ms`, `DoubleTap` `2 × 80 ms`, `Warning` `1 × 300 ms`, `Critical` `3 × 400 ms`) via `rumbleCmd`/`rumbleSeq` when desired.

## Consequences

- **Positive**: Out-of-the-box Tier 1 wireless support for PS5, PS4, Xbox Series, and legacy/modern Xbox One controllers on readily available `4 MB` 38-pin `WROOM-32` USB-C DevKits; reliable Xbox BLE auto-reconnection under **Convention Lock** via `uni_bt_allowlist`; safe isolated `1S` charging and single-battery build rule; pre-routed `MAX3421E` USB-A upgrade path for Tier 2 with upstream `tusb_xinput` bugs eliminated upfront.
- **Negative / Trade-offs**: Builders wanting wired USB or Xbox 360 dongle support wait for Tier 2 firmware and add a ~$3–$4 `HW-244` `MAX3421E` module (cutting its factory `3.3 V VBUS` jumper trace); builders must choose either `18650` or `JST-PH` at assembly time rather than soldering both simultaneously.
