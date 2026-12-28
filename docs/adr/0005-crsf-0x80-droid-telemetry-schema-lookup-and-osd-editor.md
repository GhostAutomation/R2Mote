# ADR 0005: CRSF `0x80` (`0xF2`) Droid Telemetry Schema, Generic Sound/FX Lookup, and Unified OSD Screen Layout Editor

- **Status**: Accepted (Amended 2026-12-28 by [ADR 0006](./0006-r2mote-droid-client-library-and-c2b5-can-integration.md), primary-source ExpressLRS `RXOTAConnector` audit, and 2-tier OSD phasing)
- **Date**: 2026-12-28
- **Deciders**: Romain Prevot
- **Context Ticket**: [Define CRSF 0x80 Droid Telemetry key-value schema, sound/FX lookup, and diagnostic pages](https://github.com/GhostAutomation/R2Mote/issues/9)
- **Related ADRs**: [ADR 0001](./0001-24ghz-stock-elrs-v4-full-res-and-crsf-telemetry.md), [ADR 0002](./0002-r2mote-lite-esp32-optional-max3421e-and-dual-1s-power.md), [ADR 0003](./0003-static-web-flasher-nvs-split-and-button-ota-workflow.md), [ADR 0004](./0004-r2mote-rx-interfaces-shared-display-footprints-and-end-to-end-failsafe.md), [ADR 0006](./0006-r2mote-droid-client-library-and-c2b5-can-integration.md)

## Context

[ADR 0001](./0001-24ghz-stock-elrs-v4-full-res-and-crsf-telemetry.md) locked the downlink telemetry transport to Stock ExpressLRS v4 **CRSF `0x80` (`ARDUPILOT_RESP` sub-type `0xF2` multi-value passthrough, up to 9 `appid:uint16` + `value:uint32` slots / 54 bytes per frame)** alongside standard **`0x08` (`BATTERY_SENSOR`)** and **`0x21` (`FLIGHT_MODE`)**. Meanwhile, [ADR 0002](./0002-r2mote-lite-esp32-optional-max3421e-and-dual-1s-power.md) defined the **Controller Rumble** vocabulary, [ADR 0003](./0003-static-web-flasher-nvs-split-and-button-ota-workflow.md) established the zero-backend **R2Mote Web Flasher** with `LittleFS` storage (`128 KB` on Stage 1 `4 MB` `min_spiffs.csv`, `1.5 MB` on Stage 2 `8 MB` `default_8MB.csv`—more than enough for `< 16 KB` JSON lookup/layout files), and [ADR 0004](./0004-r2mote-rx-interfaces-shared-display-footprints-and-end-to-end-failsafe.md) standardized shared unpopulated `4-pin I2C` and `8-pin SPI` display footprints across both **R2Mote Lite** and **R2Mote RX** without adding dedicated screen-navigation buttons.

Four architectural decisions had to be settled to make **Droid Telemetry** end-to-end actionable without coupling **R2Mote** to any single droid's internal sound/choreography list or starving ExpressLRS's telemetry queue:

1. **Single-Frame Key-Value Allocation & `RXOTAConnector` FIFO Behavior**:
   - Packing all core droid health, battery, sound, FX, and rumble fields into `<= 6–8` compact slots preserves low-latency updates while leaving dedicated `appid` headroom for custom community droid messages.
   - Primary-source inspection of ExpressLRS v4 (`CRSFRouter.cpp` and `RXOTAConnector.cpp`) confirmed that `0x80` (`0xF2`) frames are parsed as extended headers (`payload[0] = 0xF2` as `dest_addr`, `payload[1] = count` as `orig_addr`) and appended to a **FIFO telemetry queue (`ACTION_APPEND`)** rather than overwriting prior pending frames in place. Keeping `count` within `1..9`, sending only dirty/changed slots on events, and enforcing `Telem Ratio` `1:4` or `1:8` prevents FIFO backlog.
2. **Low-Latency Event Updates & Deduplicated Haptic Commands**: Fixed slow polling adds lag on OSD state updates and droid haptic notifications, while raw state repetition over RF can cause duplicate rumbles unless discrete commands carry a monotonic sequence counter.
3. **Droid-Agnostic Human-Readable Sound/FX Naming**: Hardcoding a C2B5-specific sound or FX list inside **R2Mote** firmware or **R2Mote Web Flasher** would break community reusability and drift whenever a builder reorders SD-card tracks.
4. **Pragmatic Two-Tier Display Delivery (Fixed MVP Diagnostic Screen -> Drag-and-Drop OSD Editor)**: Delivering a clean, deterministic built-in diagnostic layout in **Tier 1** gets **C2B5** convention-ready rapidly without blocking on frontend WYSIWYG tooling, while designing the underlying tile-grid widget renderer from the start makes **Tier 2**'s Betaflight-OSD-style drag-and-drop editor a seamless extension.

## Decision

### 1. Dedicated `0x5200–0x520F` CRSF `0x80` (`0xF2`) `appid` Schema

Allocate the **`0x5200–0x520F`** (`0x52` = `'R'` for **R2Mote**, clear of ArduPilot `0x5000–0x500F` and FrSky `0x0000–0x0FFF`) namespace, fitting all core **Droid Telemetry** inside **`count <= 9` (`0x01..0x09`) slots** of a single `0x80` (`0xF2`) frame:

| `appid` | Slot Name | `uint32` Bit Packing | Notes |
| :--- | :--- | :--- | :--- |
| `0x5200` | **System & CAN Health** | `[15:0]` `onlineBoardsMask` · `[23:16]` `statusFlags` (`armed`, `failsafe`, `charging`, `alarmLevel[1:0]`, reserved) · `[27:24]` `protoVer` (`1`) · `[31:28]` `frameSeq` | Supports up to 16 bus nodes (C2B5 uses bits `0..4` for `Kernel`, `FrontPanel`, `Drive`, `Dome`, `R2MoteRx`). |
| `0x5201` | **Battery Levels & Flags** | 3 packs (`Left` `[9:0]`, `Right` `[19:10]`, `Dome` `[29:20]`): each 10 bits = `present(1)` + `level(2: Low/Med/High/Unk)` + `pct(7: 0..100, 127=unknown)` · `[31:30]` reserved | Immediately supports C2B5's current discrete `BatteryLevel` (`pct = 127`) and upgrades seamlessly to percentages and dome packs. |
| `0x5202` | **Battery Voltages L/R** *(optional)* | `[15:0]` `left_mV` (`0` = unmeasured) · `[31:16]` `right_mV` (`0` = unmeasured) | Omitted from the `0xF2` frame when neither voltage is reported. |
| `0x5203` | **Battery Voltages Dome/RX** *(optional)* | `[15:0]` `dome_mV` (`0` = unmeasured) · `[31:16]` `rxVin_mV` (`0` = unmeasured) | Omitted when unmeasured; carries **R2Mote RX** input rail sensing (`ADC_PWR`) when populated. |
| `0x5204` | **Active Sound** | `[0]` `isPlaying` · `[7:1]` `soundSeq` (7-bit monotonic counter) · `[15:8]` `soundBank` (`0` = none/direct) · `[31:16]` `soundTrack` (`1..65535`) | Visual **OSD Layout** only (wakes sleeping OLED; never triggers automatic rumble). |
| `0x5205` | **Active FX & Droid Notify** | `[7:0]` `activeEffectId` (`0` = idle/normal) · `[15:8]` `fxSeq` (8-bit monotonic counter) · `[23:16]` `rumbleCmd` (`0` = none, `1..4` = `R2Notify` pattern) · `[31:24]` `rumbleSeq` (8-bit monotonic counter) | `activeEffectId`/`fxSeq` update visual OSD widgets; explicit droid haptic notifications fire only when `rumbleSeq` advances. |
| `0x520E–0x520F` | **Custom Community Slots** *(optional)* | User-defined `uint32` payloads (`CUSTOM_0`, `CUSTOM_1`) | Reserved for community droids (e.g., motor temperature, fault code, or custom telemetry widgets) without protocol changes. |

### 2. Dirty-Slot FIFO Cadence, `Telem Ratio` Enforcement, & Explicit `Controller Rumble`

- **FIFO-Safe Dirty-Slot Cadence & `Telem Ratio` (`1:4` / `1:8`)**:
  - On boot, **R2Mote Lite** enforces ExpressLRS **`Telem Ratio` = `1:4` or `1:8`** over CRSF so downlink bandwidth drains queued frames in `< 30–50 ms`.
  - On any state change (sound start/stop, FX change, CAN board drop, battery alarm, or explicit `rumbleCmd`), **R2Mote RX** emits a compact `0x80` (`0xF2`) frame carrying **only the dirty/changed `appid` slots** (`count` in `1..9`, rate-limited to `<= 4–5 Hz` / `200–250 ms` minimum interval), complemented by a **`1 Hz` full-state periodic heartbeat** so `RXOTAConnector`'s `ACTION_APPEND` FIFO never accumulates stale frames.
- **Standard CRSF Companion Frames**: Emit CRSF **`0x08` (`BATTERY_SENSOR`)** at `1 Hz` and **`0x21` (`FLIGHT_MODE`, <= 16 ASCII chars)** on state change + `1 Hz` (`FX #8`, `FAILSAFE`, or droid short label) for backup EdgeTX compatibility.
- **Per-Category Configurable `Controller Rumble` & Explicit `rx.notify()`**:
  - Sound (`0x5204`) and FX (`0x5205` `fxSeq`) state changes are **strictly visual on the OSD** and never auto-trigger **Controller Rumble** on **R2Mote Lite**.
  - **R2Mote Lite** runs its autonomous system/safety alerts ([ADR 0002](./0002-r2mote-lite-esp32-optional-max3421e-and-dual-1s-power.md)) and honors explicit droid-sent `rumbleCmd` notifications (`ShortTick`, `DoubleTap`, `Warning`, `Critical`) whenever `rumbleSeq` advances—with **every single category, including vital safety alerts, individually toggleable in `NVS` via `R2Mote Web Flasher`**.

### 3. Generic User-Defined `LittleFS` Sound/FX Lookup + `0x21` Fallback (Tier 1 IDs -> Tier 2 JSON Tables)

- Keep **R2Mote** 100% **droid-agnostic**: ship **zero hardcoded droid-specific sound or FX lists** in firmware or **R2Mote Web Flasher**.
- **Tier 1 MVP**: Displays deterministic compact identifiers (`FX #8`, `SND B2 #42`, or the CRSF `0x21` short ASCII string when present).
- **Tier 2 Extension**: Loads optional user-defined human-readable lookup tables (`fx.json` and `sounds.json`, `< 8 KB`, easily fitting inside Stage 1's `128 KB` `LittleFS` partition) edited or imported/exported as `.json` inside **R2Mote Web Flasher**, falling back automatically to numeric IDs for unmapped entries.

### 4. Phased OSD Engine: Tier 1 Built-In Diagnostic Layout -> Tier 2 Betaflight-OSD Drag-and-Drop Editor

- **Tier 1 (C2B5 Convention MVP — Built-In Tile-Grid Diagnostic Screen)**:
  - Ships clean firmware-default single-page layouts for `I2C` OLED (`128×32`, `128×64`) and `SPI` TFT (`160×80`, `240×240`) displays showing RF `LQ`/`RSSI`, arm/failsafe state, gamepad/Lite battery, C2B5 `Left`/`Right` battery state, CAN node presence, and active FX/sound ID, with OLED dim/sleep burn-in protection (`2 min` default, waking on alarm, event, or button press).
- **Tier 2 (Community & Advanced UX — WYSIWYG Drag-and-Drop Multi-Page Editor, `display_layout.json`)**:
  - Exposes a **Betaflight-OSD-style drag-and-drop Screen Layout Editor** inside **R2Mote Web Flasher** across `1..N` pages (`1–6` pages) over the shared widget catalog (`RF_LQ`, `RF_RSSI`, `ARM_STATE`, `BAT_DROID_L/R/DOME`, `CAN_BOARDS`, `ACTIVE_FX`, `ACTIVE_SOUND`, `STICKS_BAR`, `BUTTONS_HEX`, `CUSTOM_0/1`, `BAT_PAD`, `BAT_LITE`, `PAD_TRANSPORT`, `ELRS_PWR`, `RX_BUSES`, `RX_VIN`, `RX_FAILSAFE`), persisted to `display_layout.json` on `LittleFS`.
  - **Zero-Extra-Button Page Navigation**: **R2Mote Lite** cycles pages on a short press (`< 500 ms`) of `PAIR` (with `30 s` auto-return to Page 0), while **R2Mote RX** uses an NVS-configurable auto-cycle timer (`0` = fixed page, or `3–10 s` per page) so `BIND / WIFI` stays strictly single-purpose.

## Consequences

- **Positive**: Complete **Droid Telemetry** fits in `<= 9` slots of a single `0x80` (`0xF2`) frame with zero `CRSFRouter` address collisions and zero `RXOTAConnector` FIFO lag; Tier 1 gets a clean convention diagnostic display quickly without blocking on complex web-editor UI, while Tier 2 delivers full Betaflight-style multi-page customization and human-readable sound/FX lookup on the exact same firmware foundation.
- **Negative / Trade-offs**: Custom drag-and-drop OSD page layouts and human-readable `fx.json`/`sounds.json` labels arrive in Tier 2 (Tier 1 displays fixed layouts with numeric/short ASCII FX & sound IDs).
