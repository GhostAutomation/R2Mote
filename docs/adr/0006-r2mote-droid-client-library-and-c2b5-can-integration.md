# ADR 0006: `R2MoteDroid` Dual-Style Client Library, Explicit `rx.notify()` Haptics, and C2B5 Native CAN Integration

- **Status**: Accepted (Amended 2026-12-28 with 2-tier C2B5 MVP vs standalone community SDK delivery split)
- **Date**: 2026-12-28
- **Deciders**: Romain Prevot
- **Context Ticket**: [Define C2B5 KernelApp integration (R2Mote Framed UART vs CAN, input arbitration, and telemetry export)](https://github.com/GhostAutomation/R2Mote/issues/11)
- **Related ADRs**: [ADR 0001](./0001-24ghz-stock-elrs-v4-full-res-and-crsf-telemetry.md), [ADR 0002](./0002-r2mote-lite-esp32-optional-max3421e-and-dual-1s-power.md), [ADR 0003](./0003-static-web-flasher-nvs-split-and-button-ota-workflow.md), [ADR 0004](./0004-r2mote-rx-interfaces-shared-display-footprints-and-end-to-end-failsafe.md), [ADR 0005](./0005-crsf-0x80-droid-telemetry-schema-lookup-and-osd-editor.md), [ADR 0007](./0007-stage1-carrier-board-pinout-power-bom-and-pcb-layout.md)

## Context

Integrating **R2Mote RX** into `GhostAutomation/C2B5` (`apps/firmware/body/kernel`) while keeping **R2Mote** adoptable by R2 Builders running **SHADOW / SHADOW MD**, **Padawan360**, MarcDuino-master sketches, or legacy `GhostAutomation/R2D2` code surfaced four engineering constraints:

1. **Hardware UART Saturation on C2B5 `Kernel` (`ESP32-S3`)**:
   - On `ESP32-S3-DevKitC-1-N16R8V`, USB console logs use native `USB-CDC`, leaving **only 3 hardware UART controllers (`UART0`, `UART1`, `UART2`)**—and **all three are verified occupied at `9,600` baud** in `KernelApp`:
     - `Serial0` (`UART0`, `GPIO17`/`GPIO18`): `DFPlayer Mini` (`9,600` baud bidirectional);
     - `Serial1` (`UART1`, `GPIO16` TX): legacy dome `Teeces` display line (`9,600` baud);
     - `Serial2` (`UART2`, `GPIO21` TX): `SyRen 10` dome rotation controller (`9,600` baud simplified serial).
   - Because each `ESP32-S3` UART peripheral shares a single baud-rate divider between TX and RX, opening a 4th high-speed (`115,200` or `420,000` baud) **R2Mote Framed UART** channel on `C2B5 Kernel` is impossible without displacing existing hardware peripherals. Conversely, C2B5 already links all body and dome boards over a unified differential **CAN bus** (`GPIO6`/`GPIO7`, `125 kbps` transitional -> `500 kbps` target), where `CanProtocol.h` and `FrontApp.cpp` accept extending `0x100` (`ControllerState`) from 5 to 6 bytes cleanly alongside `0x101` (`ControllerAnalog`).
2. **Bridging Two Community Coding Idioms (`USB_Host_Shield_2.0` Polling vs Modern Callbacks)**:
   - Community R2 Builders migrating from **SHADOW MD**, **Padawan360**, MarcDuino-master sketches, or `GhostAutomation/R2D2` often run 8-bit **Arduino Mega 2560 (`AVR`, no C++ STL / `std::function`)** and write `loop()` polling calls modeled on `USB_Host_Shield_2.0` (`PS3BT`, `PS4BT`, `XBOXRECV`): `getButtonClick(...)`, `getButtonPress(...)`, `getAnalogHat(...)`, and `0..255` analog trigger pressure—treating **`L2`/`LT` and `R2`/`RT` as standard buttons** rather than C2B5-specific "modifier" concepts (`onlyMod` / `bothMods`).
   - Meanwhile, modern 32-bit ESP32 codebases (`C2B5`) benefit from clean declarative callbacks (`rx.on(R2Btn::RT | R2Btn::A, [this]() { ... })`) with exact multi-button chord matching so single-button bindings never misfire during chords.
3. **Continuous Periodic Heartbeat During Idle Driving & Droid-Owned State**:
   - Raw BLE gamepads only transmit HID notifications when an input changes, which previously led `C2B5` into refreshing `lastRxMs_ = nowMs` whenever `isConnected()` stayed `true`—masking RF drops for the full `4–5 s` BLE supervision timeout. With **R2Mote**, standing still in a convention hall with hands off the sticks must keep latched droid modes (such as `Menu`-toggled drive enable) active indefinitely via continuous periodic frames, while genuine link loss trips failsafe within `< 250–300 ms`.
4. **Non-Intrusive Haptics & Two-Tier Engineering Focus**:
   - Auto-vibrating the gamepad on every R2 sound (`soundSeq`) or choreography (`fxSeq`) quickly becomes fatiguing, and operators need per-category toggles in **R2Mote Web Flasher** across all rumble alerts. Furthermore, **C2B5** native CAN integration should ship first in **Tier 1 MVP** before spending engineering cycles on `AVR` Mega 8-bit portability and community UART packaging in **Tier 2**.

## Decision

### 1. Two-Tier Rollout: C2B5 Native CAN MVP (Tier 1) -> Universal `R2MoteDroid` Community SDK (Tier 2)

- **Tier 1 (C2B5 Convention MVP)**: Implement the C2B5 CAN protocol integration (`BoardId::R2MoteRx = 4`, `50 Hz` + button-edge `0x100`/`0x101`, `< 250–300 ms` `emergencyStop()` failsafe + `Menu`-only arming, `[env:usb-ble-pad]` bench split, direct `0x300` battery snooping, and event-driven `0x310`/`0x311` telemetry with explicit `rumbleCmd`/`rumbleSeq` haptic notifications) directly on `ESP32`/`ESP32-S3`.
- **Tier 2 (Community Ecosystem)**: Extract and publish the standalone header-light Arduino & PlatformIO **`R2MoteDroid`** C++ client library (`libs/r2mote-droid`, zero dynamic heap allocation, verified across `AVR` Arduino Mega 2560, `ESP32`/`ESP32-S3`, `RP2040`, and `ARM`/`Teensy`) decoupled from transport via two lightweight adapters:
  - **`R2MoteUart`**: Encodes/decodes **R2Mote Framed UART** (`115,200` or `420,000` baud, `CRC8`) over any Arduino `Stream` / `HardwareSerial` for SHADOW, Padawan, MarcDuino-master, and standalone ESP32/Mega droids.
  - **`R2MoteCan`**: Consumes and emits compact 8-byte CAN 2.0A frames (`0x100`, `0x101`, `0x310`, `0x311`) for C2B5 (`TWAI`) and `MCP2515`-based CAN droids.

#### Unified Button, Chord, and Analog Trigger Model (Zero C2B5-Specific `"Mod"` Jargon)

- **First-Class `LT`/`L2` and `RT`/`R2` Buttons + Dual Xbox/PlayStation Aliases**:
  - `R2Btn` represents all 16 digital buttons (`bits 0..15`) **plus `LT` (`L2`) and `RT` (`R2`) as standard buttons (`bits 16..17`)** in a unified `uint32_t` mask, digitized from analog trigger pressure using built-in Schmitt-trigger hysteresis (`>= 0.55` / `140` ON, `< 0.45` / `115` OFF).
  - Every `R2Btn` value provides side-by-side **Xbox** and **PlayStation** aliases (`A`/`Cross`, `B`/`Circle`, `X`/`Square`, `Y`/`Triangle`, `LB`/`L1`, `RB`/`R1`, `LT`/`L2`, `RT`/`R2`, `L3`/`LeftStick`, `R3`/`RightStick`, `View`/`Select`/`Share`/`Create`, `Menu`/`Start`/`Options`, `Guide`/`Xbox`/`PS`), with no separate `Mod` / `bothMods` API.
- **Full Analog Trigger Pressure Access**:
  - `rx.trigger(R2Axis::LT)` / `rx.trigger(R2Axis::RT)` returns normalized `0.0f .. 1.0f` (`float`).
  - `rx.triggerRaw(R2Axis::LT)` / `rx.analogButton(R2Btn::LT)` returns `0 .. 255` (`uint8_t`, matching `USB_Host_Shield_2.0`'s analog `getButtonPress(L2)` / `getButtonPress(R2)` range for SHADOW and Padawan sketches).

#### Two Coexisting Consumption Styles on the Same `R2MoteDroid` Instance

1. **Style 1 — Classic Polling in `loop()` (`USB_Host_Shield_2.0` / SHADOW / Padawan / Legacy R2D2 Style)**:
   - Link state: `rx.update(nowMs)`, `rx.connected()` (`true` iff fresh frames are arriving and `failsafe == false`), `rx.failsafe()`, `rx.linkQuality()`, `rx.padBattery()`.
   - Digital & chord state: `rx.pressed(btnOrChord)` (alias `getButtonPress`), `rx.clicked(btnOrChord)` (alias `getButtonClick`), `rx.released(btn)`, `rx.heldMs(btn)`.
   - Analog sticks & triggers: `rx.stick(axis)` (`-1.0f..+1.0f`), `rx.analogHat(axis)` (`-32767..+32767`), `rx.analogHatU8(axis)` (`0..255`, `127` neutral), `rx.trigger(axis)` (`0.0f..1.0f`), and `rx.triggerRaw(axis)` / `rx.analogButton(btn)` (`0..255`).
2. **Style 2 — Declarative Callbacks in `setup()` (`rx.on(...)`)**:
   - Backed by a fixed static slot table (`R2MOTE_MAX_BINDINGS`, default `24`, using `std::function<void()>` on 32-bit MCUs and `void(*)()` on `AVR` Mega).
   - `rx.on(chordMask, callback, matchMode = R2Match::Exact)` triggers on rising-edge click with **exact chord matching (`R2Match::Exact`)** by default so pressing `R2Btn::RT | R2Btn::A` never accidentally fires `rx.on(R2Btn::A, ...)`.
   - `rx.onHold(chordMask, callbackBool)`, `rx.onConnect(cb)`, and `rx.onFailsafe(cb)` handle continuous holds and link transitions.

### 2. Explicit `rx.notify(...)` Haptic API & Per-Category Web Flasher Rumble Controls

- **No Automatic Sound or FX Vibration**: Active sound (`0x5204`) and active FX (`0x5205` `fxSeq`) updates are **strictly visual** on the **OSD Layout**; **R2Mote Lite** never vibrates automatically on `soundSeq` or `fxSeq` increments.
- **Explicit Droid Notification Method (`rx.notify`)**: Populates `rumbleCmd` and increments `rumbleSeq` in telemetry slot `0x5205` with four standard droid-initiated patterns:
  1. `R2Notify::ShortTick` (`1 × 50 ms` `Weak` — e.g., confirming `Menu` drive arm/disarm or `R3` speed step);
  2. `R2Notify::DoubleTap` (`2 × 80 ms` `Weak` — mode confirmation);
  3. `R2Notify::Warning` (`1 × 300 ms` `Strong` — droid warning);
  4. `R2Notify::Critical` (`3 × 400 ms` `Strong` — urgent droid alert).
- **Per-Category Web Flasher Configuration (Including Vital Alerts)**: Inside **R2Mote Web Flasher** (`NVS`), **every** **Controller Rumble** category—`Link Ready`, `RF Failsafe`, `Droid Battery / CAN Alarm`, `Operator Low Battery`, and `Droid Notify Commands`, alongside the master rumble toggle—is **individually configurable/toggleable** by the operator.

### 3. C2B5 `KernelApp` Native CAN Integration, Continuous `50 Hz` Stream, & Compile-Time Input Split (Tier 1 MVP)

- **100% CAN Bus Integration on C2B5 (`BoardId::R2MoteRx = 4`)**:
  - Connect **R2Mote RX** directly to the C2B5 CAN harness (`125 kbps` transitional -> `500 kbps` target via `NVS`), announcing `BoardId::R2MoteRx = 4` on `0x010` (`kCanIdBoardAnnounce`) in response to `0x011` (`kCanIdBoardCheck`) so `BoardMonitor` and **R2Mote App** monitor **R2Mote RX** health automatically with zero extra UART wiring on `C2B5 Kernel`.
  - Reuse `CanProtocol.h` controller broadcast IDs without bus duplication:
    - **`0x100` (`kCanIdControllerState`, extended backward-compatibly from 5 to 6 bytes)**: `[buttonsLo:u8, buttonsHi:u8, clickedLo:u8, clickedHi:u8, padBatteryPct:u8, linkFlags:u8]` where `linkFlags` encodes `bit0 = connected/armed`, `bit1 = failsafe`, `bits[7:2] = linkQualityPct / 2` (`0..50`).
    - **`0x101` (`kCanIdControllerAnalog`, 6 bytes unchanged)**: `[lx:u8, ly:u8, rx:u8, ry:u8, leftTrigger:u8, rightTrigger:u8]`.
- **Continuous `50 Hz` Periodic Frames & Deterministic Safety Cutoff**:
  - While the controller and RF link are healthy, **R2Mote RX** emits `0x100` + `0x101` **continuously at `50 Hz` (`20 ms` period)** plus immediate button-click edge frames (halving C2B5's prior `100 Hz` CAN controller traffic to `~10%` of `125 kbps` and `2.5%` of `500 kbps`), **even when all sticks and buttons remain untouched**. Latched droid states such as `Menu` drive-enable stay active indefinitely while standing idle.
  - Whenever **R2Mote RX** sets `failsafe = 1` / `connected = 0` (`< 250 ms` on BT or RF loss) **or** `KernelApp` receives no `0x100` frame within **`300 ms`** (CAN harness fault), `KernelApp` immediately executes `emergencyStop()`—disabling `Drivetrain` (requiring a deliberate `Menu` click after link and `200 ms` neutral anti-lurch recovery), stopping `DomeRotation`, and stopping `FireExtinguisher`.
  - Remove the non-working `LT + RT + Xbox` BLE `powerOff()` chord from `KernelApp`; keep `Menu` as the sole drive toggle in `KernelApp`.
- **Compile-Time `ControllerSource` Split (`[env:usb]` / `[env:ota]` vs `[env:usb-ble-pad]`)**:
  - Default C2B5 production builds (`[env:usb]`, `[env:ota]`) compile with CAN input only, omitting `BLEGamepadClient` and background BLE scanning so `ESP32-S3`'s 2.4 GHz BLE radio is 100% dedicated to **R2Mote App** (`BleConfigService`), while `[env:usb-ble-pad]` retains `BLEGamepadClient` (with fixed `400–500 ms` BLE supervision timeout per [GhostAutomation/C2B5#2](https://github.com/GhostAutomation/C2B5/issues/2)) for bare-board bench testing.
  - `Kernel` built-in WS2812B RGB LED (`GPIO48`) reflects live link state: **Solid Blue / Green** = active `R2Mote` controller link (disarmed / drive-enabled), **Breathing Amber** = **R2Mote RX** online on CAN awaiting controller link, **Red** = **R2Mote RX** offline or in failsafe.

### 4. C2B5 `Droid Telemetry` Export (`0x300` Direct Snoop + `0x310`/`0x311` in Tier 1; JSON Lookup Generator in Tier 2)

- **Direct `0x300` Battery Snooping (Tier 1)**: **R2Mote RX** listens directly on the CAN bus to `0x300` (`kCanIdBatteryState`: `[batteryId:u8, level:u8]`, with reserved bytes `2..4` carrying `[pct:u8 (127=unknown), millivolts:u16le (0=unmeasured)]` once C2B5's dual `Battery Monitor` nodes are installed), populating CRSF `0x80` slots `0x5201` and `0x5202` with zero `Kernel` relay overhead.
- **Event-Driven `Kernel -> CAN` Telemetry Frames (Tier 1, `<= 4–5 Hz` on change + `1 Hz` heartbeat, `< 0.2%` CAN load)**:
  - **`0x310` (`kCanIdDroidTelemetry`, 8 bytes)**: `[onlineBoardsMask:u8, statusFlags:u8 (bit0=driveEnabled, bit1=failsafe, bit2=chargingMode, bit3=soundReady), activeEffectId:u8 (0=Normal/idle, 1..11=FX), fxSeq:u8, rumbleCmd:u8, rumbleSeq:u8, driveSpeedPct:u8, volume:u8]` -> populates `0x5200` and `0x5205`.
  - **`0x311` (`kCanIdSoundTelemetry`, 4 bytes)**: `[playAndSeq:u8 (bit0=isPlaying, bits[7:1]=soundSeq), soundBank:u8, soundTrack:u16le]` driven by non-blocking `DfPlayerSoundPlayer::poll()` (`DFPlayerPlayFinished` `0x3D` on `GPIO18` per [GhostAutomation/C2B5#1](https://github.com/GhostAutomation/C2B5/issues/1)) -> populates `0x5204`.
- **Bidirectional `R2Mote App` Status (Tier 1) & Static JSON Lookup Export (Tier 2)**:
  - `KernelApp` feeds `BoardId::R2MoteRx` online status and `0x100` `padBatteryPct` into `DroidStatus` (`protocol.yaml`) for **R2Mote App**.
  - In **Tier 2**, `GhostAutomation/C2B5` adds a lightweight generator script exporting `EffectId` and `SoundBanks.h` into `fx.json` and `sounds.json` for one-click import into **R2Mote Web Flasher**.

## Consequences

- **Positive**: Zero hardware UART conflict on C2B5 `Kernel`; CAN controller bus load cut in half (`100 Hz` -> `50 Hz`); focused Tier 1 path getting C2B5 driving reliably on ExpressLRS without delaying on 8-bit `AVR` packaging, followed by a clean drop-in community `R2MoteDroid` SDK in Tier 2.
- **Negative / Trade-offs**: Community Arduino Mega (`AVR`) builders wait for Tier 2 to consume the packaged `R2MoteDroid` UART/CAN library; fixed compile-time callback table (`default 24 slots`) avoids heap allocation on `8 KB` RAM `AVR` targets.
