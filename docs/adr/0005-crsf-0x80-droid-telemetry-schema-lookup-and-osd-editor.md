# ADR 0005: CRSF `0x80` (`0xF2`) Droid Telemetry Schema, Generic Sound/FX Lookup, and Unified OSD Screen Layout Editor

- **Status**: Accepted (Amended 2026-12-28 by [ADR 0006](./0006-r2mote-droid-client-library-and-c2b5-can-integration.md))
- **Date**: 2026-12-28
- **Deciders**: Romain Prevot
- **Context Ticket**: [Define CRSF 0x80 Droid Telemetry key-value schema, sound/FX lookup, and diagnostic pages](https://github.com/GhostAutomation/R2Mote/issues/9)
- **Related ADRs**: [ADR 0001](./0001-24ghz-stock-elrs-v4-full-res-and-crsf-telemetry.md), [ADR 0002](./0002-r2mote-lite-esp32-optional-max3421e-and-dual-1s-power.md), [ADR 0003](./0003-static-web-flasher-nvs-split-and-button-ota-workflow.md), [ADR 0004](./0004-r2mote-rx-interfaces-shared-display-footprints-and-end-to-end-failsafe.md), [ADR 0006](./0006-r2mote-droid-client-library-and-c2b5-can-integration.md)

## Context

[ADR 0001](./0001-24ghz-stock-elrs-v4-full-res-and-crsf-telemetry.md) locked the downlink telemetry transport to Stock ExpressLRS v4 **CRSF `0x80` (`ARDUPILOT_RESP` sub-type `0xF2` multi-value passthrough, up to 9 `appid:uint16` + `value:uint32` slots / 54 bytes per frame)** alongside standard **`0x08` (`BATTERY_SENSOR`)** and **`0x21` (`FLIGHT_MODE`)**. Meanwhile, [ADR 0002](./0002-r2mote-lite-esp32-optional-max3421e-and-dual-1s-power.md) defined the **Controller Rumble** vocabulary, [ADR 0003](./0003-static-web-flasher-nvs-split-and-button-ota-workflow.md) established the zero-backend **R2Mote Web Flasher** with `LittleFS` storage (`1.5 MB` on `8 MB` `N8`, `128 KB` on `4 MB` compat), and [ADR 0004](./0004-r2mote-rx-interfaces-shared-display-footprints-and-end-to-end-failsafe.md) standardized shared unpopulated `4-pin I2C` and `8-pin SPI` display footprints across both **R2Mote Lite** and **R2Mote RX** without adding dedicated screen-navigation buttons.

Four architectural decisions remained to make **Droid Telemetry** end-to-end actionable without coupling **R2Mote** to any single droid's internal sound or choreography list:

1. **Single-Frame Key-Value Allocation & Community Extensibility**: Fragmenting telemetry across 10+ round-robin packets increases display latency and complicates parsing, whereas packing all core droid health, battery, sound, FX, and rumble fields into a single `0xF2` frame (`<= 36 bytes`) preserves instant updates while leaving dedicated `appid` headroom for custom community droid messages.
2. **Low-Latency Event Updates & Deduplicated Haptic Commands**: Fixed slow polling adds up to `500 ms` lag on OSD state updates and droid haptic notifications, while raw state repetition over RF can cause duplicate rumbles unless discrete commands carry a monotonic sequence counter.
3. **Droid-Agnostic Human-Readable Sound/FX Naming**: Hardcoding a C2B5-specific sound or FX list inside **R2Mote** firmware or **R2Mote Web Flasher** would break community reusability and drift whenever a builder reorders SD-card tracks.
4. **Multi-Size Optional Display UX Without Extra Hardware Buttons**: Builders install anything from `128×32` monochrome I2C OLEDs to `240×240` color SPI TFTs. Hardcoded static layouts waste space on large screens and overflow small ones, while adding physical navigation buttons bloats both **Carrier Board** BOMs and enclosures.

## Decision

### 1. Dedicated `0x5200–0x520F` CRSF `0x80` (`0xF2`) `appid` Schema

Allocate the **`0x5200–0x520F`** (`0x52` = `'R'` for **R2Mote**, clear of ArduPilot `0x5000–0x500F` and FrSky `0x0000–0x0FFF`) namespace, fitting all core **Droid Telemetry** inside a **single `0x80` (`0xF2`) multi-value frame**:

| `appid` | Slot Name | `uint32` Bit Packing | Notes |
| :--- | :--- | :--- | :--- |
| `0x5200` | **System & CAN Health** | `[15:0]` `onlineBoardsMask` · `[23:16]` `statusFlags` (`armed`, `failsafe`, `charging`, `alarmLevel[1:0]`, reserved) · `[27:24]` `protoVer` (`1`) · `[31:28]` `frameSeq` | Supports up to 16 bus nodes (C2B5 uses bits `0..4` for `Kernel`, `FrontPanel`, `Drive`, `Dome`, `R2MoteRx`). |
| `0x5201` | **Battery Levels & Flags** | 3 packs (`Left` `[9:0]`, `Right` `[19:10]`, `Dome` `[29:20]`): each 10 bits = `present(1)` + `level(2: Low/Med/High/Unk)` + `pct(7: 0..100, 127=unknown)` · `[31:30]` reserved | Immediately supports C2B5's current discrete `BatteryLevel` (`pct = 127`) and upgrades seamlessly to percentages and dome packs. |
| `0x5202` | **Battery Voltages L/R** *(optional)* | `[15:0]` `left_mV` (`0` = unmeasured) · `[31:16]` `right_mV` (`0` = unmeasured) | Omitted from the `0xF2` frame when neither voltage is reported. |
| `0x5203` | **Battery Voltages Dome/RX** *(optional)* | `[15:0]` `dome_mV` (`0` = unmeasured) · `[31:16]` `rxVin_mV` (`0` = unmeasured) | Omitted when unmeasured; carries **R2Mote RX** input rail sensing when populated. |
| `0x5204` | **Active Sound** | `[0]` `isPlaying` · `[7:1]` `soundSeq` (7-bit monotonic counter) · `[15:8]` `soundBank` (`0` = none/direct) · `[31:16]` `soundTrack` (`1..65535`) | Visual **OSD Layout** only (wakes sleeping OLED; never triggers automatic rumble). |
| `0x5205` | **Active FX & Droid Notify** | `[7:0]` `activeEffectId` (`0` = idle/normal) · `[15:8]` `fxSeq` (8-bit monotonic counter) · `[23:16]` `rumbleCmd` (`0` = none, `1..4` = `R2Notify` pattern) · `[31:24]` `rumbleSeq` (8-bit monotonic counter) | `activeEffectId`/`fxSeq` update visual OSD widgets; explicit droid haptic notifications fire only when `rumbleSeq` advances. |
| `0x520E–0x520F` | **Custom Community Slots** *(optional)* | User-defined `uint32` payloads (`CUSTOM_0`, `CUSTOM_1`) | Reserved for community droids (e.g., motor temperature, fault code, or custom telemetry widgets) without protocol changes. |

### 2. Event-Driven Refresh Cadence & Explicit `Controller Rumble` Triggering *(Amended 2026-12-28 per [ADR 0006](./0006-r2mote-droid-client-library-and-c2b5-can-integration.md))*

- **Event-Driven + Heartbeat Cadence**: **R2Mote RX** transmits a `0x80` (`0xF2`) frame **immediately on any state change** (sound start/stop, FX change, CAN board drop, battery alarm, or explicit `rumbleCmd`), rate-limited to **`4–5 Hz`** (`200–250 ms` minimum interval), plus a full **`1 Hz` periodic heartbeat**.
- **Standard CRSF Companion Frames**: Emit CRSF **`0x08` (`BATTERY_SENSOR`)** at `1 Hz` (reporting primary droid battery voltage/percentage when available) and **`0x21` (`FLIGHT_MODE`, <= 16 ASCII chars)** on state change + `1 Hz` (e.g., `FX #8`, `FAILSAFE`, or a droid-provided short label) for backup EdgeTX compatibility.
- **Per-Category Configurable `Controller Rumble` & Explicit `rx.notify()`**:
  - Sound (`0x5204`) and FX (`0x5205` `fxSeq`) state changes are **strictly visual on the OSD** and never auto-trigger **Controller Rumble** on **R2Mote Lite**.
  - **R2Mote Lite** runs its autonomous system/safety alerts from [ADR 0002](./0002-r2mote-lite-esp32-optional-max3421e-and-dual-1s-power.md) (`Link Ready`, `RF Failsafe`, `Droid Battery/CAN Alarm`, `Operator Battery Pre-Warning`) and honors explicit droid-sent `rumbleCmd` notifications (`ShortTick`, `DoubleTap`, `Warning`, `Critical`) whenever `rumbleSeq` advances—with **every single category, including vital safety alerts, individually enableable/disableable in `NVS` via `R2Mote Web Flasher`**.

### 3. Generic User-Defined `LittleFS` Sound/FX Lookup + `0x21` Fallback

- Keep **R2Mote** 100% **droid-agnostic**: ship **zero hardcoded droid-specific sound or FX lists** in firmware or **R2Mote Web Flasher**.
- Store optional user-defined human-readable lookup tables (`fx.json` and `sounds.json` mapping `effectId`, `soundBank`, and notable `soundTrack` numbers to short display labels) on **`LittleFS`** (preserving the `20 KB` `NVS` partition for core settings per [ADR 0003](./0003-static-web-flasher-nvs-split-and-button-ota-workflow.md)), editable and importable/exportable as `.json` inside **R2Mote Web Flasher** (only compact numeric IDs travel over CAN/UART and ExpressLRS RF, consuming zero string bandwidth).
- When no custom label exists for a received ID, fall back cleanly to deterministic readable identifiers (`FX #8`, `BANK 2 #42`) or the short ASCII label received on CRSF `0x21` if the droid provides one.

### 4. Unified Betaflight-OSD-Style Drag-and-Drop Screen Layout Editor (`display_layout.json`)

- **Tile/Character Grid Engine (Shared Across `R2Mote Lite` and `R2Mote RX`)**:
  - Inside **R2Mote Web Flasher**, once a builder selects their display driver and resolution (`I2C 128×32`, `I2C 128×64`, `SPI 160×80`, `SPI 240×240`, etc.), expose a **WYSIWYG drag-and-drop Screen Layout Editor** inspired by **Betaflight OSD**.
  - Builders configure **`1..N` pages** (e.g., `1–6` pages) by dragging widgets from a fixed catalog onto a resolution-appropriate tile/character grid (e.g., `16×4`, `16×8`, `20×10`) with compact/large style flags:
    - *Shared & Telemetry Widgets*: `RF_LQ`, `RF_RSSI`, `ARM_STATE`, `BAT_DROID_L`, `BAT_DROID_R`, `BAT_DROID_DOME`, `CAN_BOARDS`, `ACTIVE_FX`, `ACTIVE_SOUND`, `STICKS_BAR`, `BUTTONS_HEX`, `CUSTOM_0`, `CUSTOM_1`.
    - *`R2Mote Lite` Widgets*: `BAT_PAD`, `BAT_LITE`, `PAD_TRANSPORT` (`BT`/`BLE`/`USB`), `ELRS_PWR`.
    - *`R2Mote RX` Widgets*: `RX_BUSES` (`CAN`/`UART`/`SBUS`/`PWM`), `RX_VIN`, `RX_FAILSAFE`.
  - Persist the customized layout as a lightweight **`display_layout.json`** file on **`LittleFS`** (included in `.json` profile export/import), with clean built-in firmware defaults per supported display profile when unconfigured.
- **Zero-Extra-Button Page Navigation & OLED Burn-In Protection**:
  - **`R2Mote Lite`**: A **short press (`< 500 ms`) on the existing `PAIR` button** cycles through the configured OSD pages (pairing remains strictly gated behind a `3 s` hold while disarmed per [ADR 0002](./0002-r2mote-lite-esp32-optional-max3421e-and-dual-1s-power.md)). Support NVS-configurable auto-return to Page 0 (`30 s` default) and OLED dim/sleep (`2 min` default, waking immediately on any alarm, FX/sound event, or `PAIR` short press).
  - **`R2Mote RX`**: Runs the exact same OSD layout engine, using an **NVS-configurable auto-cycle timer** (`0` = fixed single page, or `3–10 s` per page when `> 1` page is configured) so the physical **`BIND / WIFI`** button remains 100% single-purpose (`short press` = CRSF `RX_BIND`, `5 s hold` = **Maintenance Mode** per [ADR 0003](./0003-static-web-flasher-nvs-split-and-button-ota-workflow.md)).

## Consequences

- **Positive**: Complete **Droid Telemetry** fits in a single `0x80` (`0xF2`) frame with zero multi-packet tearing and dedicated `0x520E–0x520F` headroom for community custom messages; `< 250 ms` event-driven display and explicit `rx.notify()` haptic updates with monotonic sequence counters preventing duplicate rumbles; zero per-sound vibration fatigue; per-category NVS control over all alerts in **R2Mote Web Flasher**; zero hardcoded droid assumptions in **R2Mote**; familiar Betaflight-OSD drag-and-drop multi-page screen customization shared 100% between **R2Mote Lite** and **R2Mote RX** with zero extra hardware buttons.
- **Negative / Trade-offs**: Builders who want human-readable sound/FX names rather than numeric IDs populate or import their own JSON lookup table in **R2Mote Web Flasher** (intentional for community generality); tile-grid placement constrains widgets to grid cells rather than arbitrary pixel coordinates (accepted to guarantee overlap-free rendering across monochrome `U8g2` OLEDs and color `LovyanGFX` TFTs).
