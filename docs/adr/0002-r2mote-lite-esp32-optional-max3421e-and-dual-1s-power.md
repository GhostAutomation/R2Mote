# ADR 0002: R2Mote Lite Classic ESP32 MCU, Optional Plug-In MAX3421E USB Host, Dual 1S Power, and Haptic Vocabulary

- **Status**: Accepted (Amended 2026-12-28 by [ADR 0006](./0006-r2mote-droid-client-library-and-c2b5-can-integration.md))
- **Date**: 2026-12-27
- **Deciders**: Romain Prevot
- **Context Ticket**: [Select R2Mote Lite MCU, controller connectivity modes, rumble alerts, and enclosure form factor](https://github.com/GhostAutomation/R2Mote/issues/6)
- **Research Basis**: [Research: ESP32 gamepad input stacks (BLE, BT Classic, Rumble, and Wired USB Host)](https://github.com/GhostAutomation/R2Mote/issues/3), [Research: Browser Web Flasher, OTA, and dynamic compile-flag vs runtime configuration](https://github.com/GhostAutomation/R2Mote/issues/4)

## Context

**R2Mote Lite** must bridge off-the-shelf console controllers across the R2 Builders community (modern Xbox Series/One BLE, legacy Xbox One `1708` Bluetooth Classic, Sony PS5 DualSense, Sony PS4 DualShock 4, and optional wired USB / Xbox 360 wireless receiver fallback) to the 2.4 GHz Stock ExpressLRS `Internal RX_AS_TX` radio settled in [ADR 0001](./0001-24ghz-stock-elrs-v4-full-res-and-crsf-telemetry.md) for 8+ hours in crowded convention halls.

Three architectural trade-offs had to be resolved:

1. **Espressif Silicon Split (`BR/EDR` vs `USB OTG`) and Short-Range BLE Margin**:
   - Although C2B5 uses `ESP32-S3`, `ESP32-S3` physically omits Bluetooth Classic (`BR/EDR`) silicon and therefore cannot connect wirelessly to **PS5 DualSense**, **PS4 DualShock 4**, or pre-2021 **Xbox One S (`1708`)** controllers (which expose no BLE HOGP service).
   - Comparing official Espressif RF specifications on `1 Mbps` BLE (used by Xbox BLE HOGP), `ESP32-S3` (`-97.5 dBm` RX sensitivity, up to `+20 dBm` TX) holds a `3.5 dB` sensitivity edge over Classic `ESP32` (`ESP32-D0WD-V3` / `ESP32-WROOM-32E`, `-94 dBm` RX sensitivity, up to `+9 dBm` TX), with identical `7.5–11.25 ms` connection intervals (`MODEM_SLEEP=n`). While C2B5 suffered BLE dropouts at `5–10 m` through human crowds (`85–105 dB` path + body + chassis attenuation), placing **R2Mote Lite** in a pocket or on a belt `40–60 cm` from the operator's hands (`~44 dB` free-space loss, zero body shadowing) yields `~-40 to -45 dBm` RSSI—providing **`~50 dB` of fade margin** above Classic `ESP32`'s `-94 dBm` threshold.
2. **Wireless-First BOM Simplicity vs Optional Wired / Xbox 360 Receiver Support**:
   - Wired USB fallback and the **Xbox 360 USB Wireless Gaming Receiver (`045e:0719`)** require Full-Speed USB Host support for Microsoft Vendor Class `0xFF` (`Ryzee119/tusb_xinput` for Xbox GIP and XUSB) alongside HID `0x03` (`tuh_hid`). Because wireless Bluetooth/BLE is the primary mode for 90%+ of sessions, mandating USB Host silicon and extra USB receptacles on every base unit adds unnecessary cost and bulk for wireless-only builders.
3. **All-Day Convention Power, Hot-Swap Field Charging, and Discreet Operator Feedback**:
   - Wireless operation (`ESP32` `BTDM` + ELRS `Dynamic Power` `10–100 mW` + optional OLED) draws `~180–220 mA` at `3.7 V` (`2,200–2,500 mAh` for an 8h convention day plus reserve), rising to `~850–950 mA` at the cell if an optional USB Host port charges a depleted PS5 DualSense (`5 V @ 500 mA`). Builders already bring LiPo chargers to conventions and want rapid tool-free battery swaps, zero wrist weight on the gamepad, and zero pocket buzzers.

## Decision

1. **Base MCU & Co-Located 2.4 GHz Layout (`ESP32-WROOM-32E-N8`, 8 MB Flash)**:
   - Standardize **R2Mote Lite** on the dual-core **Classic `ESP32` (`ESP32-WROOM-32E-N8`)** with an `8 MB` dual-OTA partition scheme (`default_8MB.csv`, `3.19 MB` per OTA slot), maintaining 100% ESP-IDF/PlatformIO, `esptool-js`, and `nvs.bin` homogeneity with **R2Mote RX**.
   - Run **Bluepad32 (`BTstack` compiling both `BR/EDR` and `BLE` in one binary)** pinned to `CPU0` (`CONFIG_BTDM_CTRL_MODEM_SLEEP=n`), applying two targeted patches: (a) enabling BTstack's GATT Battery Service client (`0x180F` / `0x2A19`) so BLE Xbox controllers report `0–100%` battery on `CH9`, and (b) preserving `ctl->battery` across `uni_hid_parser_xboxone_init_report()` on legacy `BR/EDR` Xbox One controllers.
   - Pin the `420,000` baud ELRS CRSF UART task (`CONFIG_UART_ISR_IN_IRAM=y`), optional SPI USB Host task, and optional display task to `CPU1`.
   - Place the `ESP32-WROOM-32E` PCB antenna at the opposite board edge and orthogonal to the 2.4 GHz ELRS antenna (`>= 35–40 mm` separation), keeping Bluetooth TX power moderate (`0` to `+3 dBm`) alongside ELRS `Dynamic Power` to avoid mutual 2.4 GHz front-end desensitization.

2. **Modular Plug-In USB Host Option (`MAX3421E` / `HW-244` Carrying Female `USB-A`)**:
   - Keep the base **R2Mote Lite** unit to **a single USB-C port** (the DevKit UART/charging port used for `1S` charging, `esptool-js` Web Flashing, and live WebSerial configuration), with **no USB Host IC or USB-A socket required for wireless builds**.
   - Provide an unpopulated 2.54 mm header footprint on the **Carrier Board** (`3.3 V` SPI + `INT` + `RST` + switched/current-limited `5 V VBUS` at `650–800 mA` backed by a `>= 1.0 A` synchronous 5V boost converter) accepting an off-the-shelf **Mini USB Host Shield 2.0 (`HW-244` / `MAX3421E`)** that carries its own female **USB-A** connector (builders cut the module's factory `3.3 V VBUS` trace jumper so the Carrier Board supplies regulated `5 V` to `VBUS`).
   - Auto-detect `MAX3421E` over SPI at boot: when unpopulated, zero USB tasks or buffers are started; when installed, TinyUSB (`CFG_TUH_MAX3421=1`, `CFG_TUH_ENUMERATION_BUFSIZE=512`, `tuh_hid` + `Ryzee119/tusb_xinput` with GIP `0x05` init) enables wired PS5/PS4, wired Xbox Series/One (including non-Bluetooth `1537`/`1697`), wired Xbox 360 (`045e:028e`; Play & Charge `045e:028f` documented as charge-only), and the **Xbox 360 USB Wireless Receiver (`045e:0719`)**.

3. **Convention Lock & Automatic USB Input Priority**:
   - Enforce **Convention Lock** by default: **R2Mote Lite** disables incoming Bluetooth discovery/connections (`uni_bt_enable_new_connections_safe(false)`) during normal operation and accepts only the **single paired controller MAC** stored in NVS, preventing stray convention gamepads and mid-drive NVS flash XIP stalls.
   - Include a dedicated physical **`PAIR`** button on **R2Mote Lite**: holding `PAIR` for `3 s` while disarmed opens a `30 s` exclusive pairing window and replaces the stored MAC.
   - Whenever an active gamepad or wireless receiver is detected on the optional `MAX3421E` USB-A port, wired/dongle USB input automatically overrides Bluetooth without rebooting.

4. **Pocket / Belt PETG Enclosure & Dual Parallel `1S` Hot-Swap Battery Footprint**:
   - Package **R2Mote Lite** in a **pocket / belt-clip PETG enclosure** (with an optional mechanical rail/adapter for controller-clip mounting) featuring a **quick-release snap battery hatch**.
   - Route **both** a 2-pin **`JST-PH 2.0 mm` connector** (for removable flat `1S` LiPo pouches, `2,500–3,000 mAh`) **and** through-hole **`18650` cell holder pads** (`3,000–3,500 mAh`) in parallel on the shared `1S` (`3.7 V` / `4.20 V`) `VBAT` rail so builders populate whichever format matches their convention chargers—protected by an ideal P-MOSFET reverse-polarity circuit, onboard USB-C `1S` CC/CV charging, and an ADC battery divider.

5. **Zero Onboard Buzzer & Per-Category Configurable `Controller Rumble` Vocabulary** *(Amended 2026-12-28 per [ADR 0006](./0006-r2mote-droid-client-library-and-c2b5-can-integration.md))*:
   - Omit any piezo buzzer or local vibration motor from the **R2Mote Lite** PCB (visual status lives on the optional display when installed; screenless pilots rely on feel and gamepad haptics).
   - Gate **Controller Rumble** behind **both a compile-time flag (`-DR2MOTE_ENABLE_RUMBLE=0/1`) and per-category NVS toggles in `R2Mote Web Flasher`** (so every category—**including vital safety/system alerts**—can be individually enabled or disabled at flash or runtime alongside a master rumble switch), throttled to `<= 10 Hz` on `CPU1`:
     1. **Link Ready** (Gamepad + ELRS bound, NVS-toggleable): `1 × 150 ms` crisp `Weak` pulse.
     2. **RF Link Loss (`Failsafe`)** (NVS-toggleable): `3 × 120 ms` rapid `Weak` pulses (repeating every `5 s` until reconnected).
     3. **Droid Battery / CAN Bus Alarm** (via CRSF `0x80` **Droid Telemetry**, NVS-toggleable): `2 × 400 ms` heavy `Strong` rumbles (`3 × 400 ms` when critical).
     4. **Operator Battery Pre-Warning (`< 25%` and `20%` gamepad or `R2Mote Lite` cell, ahead of ~15–20% controller motor cutoff, NVS-toggleable)**: `Strong 200 ms -> Weak 200 ms` left-to-right sweep.
     5. **Explicit Droid-Initiated Notifications (`rx.notify`, NVS-toggleable)**: **Zero automatic rumble** is ever triggered by sound (`0x5204`) or FX (`0x5205` `fxSeq`) telemetry changes (which are strictly visual on the **OSD Layout**, avoiding intrusive vibrations during frequent chat or random-sound playback). Instead, the droid brain explicitly triggers haptic notifications (`ShortTick` `1 × 50 ms`, `DoubleTap` `2 × 80 ms`, `Warning` `1 × 300 ms`, `Critical` `3 × 400 ms`) via `rumbleCmd`/`rumbleSeq` when desired (e.g., drive arm/disarm or speed-level changes).

## Consequences

- **Positive**: Out-of-the-box wireless support for PS5, PS4, Xbox Series, and legacy/modern Xbox One controllers with zero extra USB Host cost on wireless builds; single unified ESP-IDF/Web Flasher ecosystem across **R2Mote Lite** and **R2Mote RX**; `+50 dB` pocket-range BLE margin; plug-in `USB-A` upgrade path for wired fallback and Xbox 360 dongles; tool-free field swapping of either `1S` LiPo pouches or `18650` cells; zero stray Bluetooth pairings in crowded halls; non-intrusive haptics with full per-alert customization in **R2Mote Web Flasher**.
- **Negative / Trade-offs**: Builders wanting wired USB or Xbox 360 dongle support add a ~$3–$4 `HW-244` `MAX3421E` module and cut its factory `3.3 V VBUS` jumper trace; screenless operators whose controller battery drops below the ~15–20% firmware rumble-cutoff threshold will receive no further vibration warnings after the `25%`/`20%` pre-warnings (accepted by design in favor of a silent, minimal pocket unit).
