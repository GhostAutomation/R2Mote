# ADR 0004: R2Mote RX Classic ESP32 Architecture, Droid Interfaces (CAN, R2Mote Framed UART, SBUS/IBUS, Optional PWM), Shared Display Footprints, Dual Power, and End-to-End Failsafe

- **Status**: Accepted (Amended 2026-12-28 following primary-source Buck/UART hardware audit and 2-tier delivery split)
- **Date**: 2026-12-27
- **Deciders**: Romain Prevot
- **Context Ticket**: [Define R2Mote RX droid interfaces (CAN, UART, SBUS, optional PWM) and display connector standard](https://github.com/GhostAutomation/R2Mote/issues/7)
- **Related ADRs**: [ADR 0001](./0001-24ghz-stock-elrs-v4-full-res-and-crsf-telemetry.md), [ADR 0002](./0002-r2mote-lite-esp32-optional-max3421e-and-dual-1s-power.md), [ADR 0003](./0003-static-web-flasher-nvs-split-and-button-ota-workflow.md), [ADR 0006](./0006-r2mote-droid-client-library-and-c2b5-can-integration.md), [ADR 0007](./0007-stage1-carrier-board-pinout-power-bom-and-pcb-layout.md)

## Context

**R2Mote RX** sits inside the droid chassis, bridging the 2.4 GHz Stock ExpressLRS receiver ([ADR 0001](./0001-24ghz-stock-elrs-v4-full-res-and-crsf-telemetry.md)) to C2B5 (`GhostAutomation/C2B5`) and diverse R2 Builders electronics while sharing a consistent optional display ecosystem and `NVS` configuration model ([ADR 0003](./0003-static-web-flasher-nvs-split-and-button-ota-workflow.md)) with **R2Mote Lite** ([ADR 0002](./0002-r2mote-lite-esp32-optional-max3421e-and-dual-1s-power.md)).

Five engineering trade-offs had to be settled:

1. **MCU Homogeneity (`ESP32-WROOM-32E`) vs `ESP32-S3` on `R2Mote RX`**:
   - Unlike **R2Mote Lite**, **R2Mote RX** requires no Bluetooth radio, whereas C2B5's `Kernel` and `Front Panel` boards use `ESP32-S3`. However, `ESP32-S3`'s `LX7` SIMD extensions offer zero practical benefit for `R2Mote RX`'s workload (`< 5%` of one `240 MHz` `LX6` core to parse `333 Hz` CRSF, emit `50–100 Hz` CAN/Serial frames, drive hardware `MCPWM`/`LEDC` timers, and refresh a `10 Hz` diagnostic screen).
   - Meanwhile, Classic **`ESP32-WROOM-32E`** (`ECO V3` silicon, fixing legacy `Rev 0/1` `TWAI` `< 250 kbps` prescaler errata; `4 MB` Flash on standard 38-pin Stage 1 DevKits and `8 MB` `N8` on Stage 2 PCBA, with `WROVER` banned so `GPIO16`/`GPIO17` remain free) provides **3 hardware UARTs** (`UART0` USB/WebSerial, `UART1` `420k` ELRS CRSF, `UART2` Droid Serial with native GPIO matrix signal inversion `UART_SIGNAL_TXD_INV` for `SBUS`), integrated `TWAI` CAN, `I2C`, and `VSPI`—collapsing the Stage 1 DevKit BOM and the CI firmware matrix to a single MCU family across both boards.
2. **C2B5 Native CAN First vs Community Serial/PWM Interfaces**:
   - On C2B5, all 3 hardware UARTs on `Kernel` (`ESP32-S3`) are already occupied at `9,600` baud ([ADR 0006](./0006-r2mote-droid-client-library-and-c2b5-can-integration.md)), making differential **CAN** (`125 kbps` transitional -> `500 kbps` target) the clean native integration path for Tier 1 MVP, while external droid codebases must **never** leak ExpressLRS/CRSF internal quirks (`11-bit` packing, `<< 1` button bitmask shifts, `CH5` arming byte, or `0x80` `0xF2` ArduPilot passthrough slots).
   - Across the broader R2 Builders community (Tier 2), builders use modern ESP32/Mega brains (`R2Mote Framed UART`, `IBUS` `115,200` baud non-inverted, or `SBUS` `100,000` baud inverted) as well as standalone motor drivers (`Sabertooth`, `SyRen`, `VESC`, `Pololu Maestro`) expecting `50 Hz` RC `PWM` pulses.
3. **Unpopulated Through-Hole Connector Philosophy & Droid Vibration**:
   - Routing all external bus, PWM, and display connectors on the Stage 1 PCB from Day 1 as **unpopulated `2.54 mm` through-hole footprints** keeps base BOM cost at `$0` for unused ports, requires zero PCB respins between Tier 1 and Tier 2, and lets builders choose between `JST-XH` housings, positive-latching `2.54 mm` headers (`KF2510` / `Molex KK 254`), `2.54 mm` mini screw terminals, or direct soldered wires with PCB strain-relief slots.
4. **Wide Droid Battery Rails (`12 V` / `24 V` `6S` vs `5 V BEC`) & Safe Live USB Diagnostics**:
   - Community droids run `12 V` (`3S`/`4S` / SLA / LiFePO4) or `24 V` (`6S LiPo` = `25.2 V` max; `24 V LiFePO4` = `29.2 V` max) main batteries alongside noisy `5 V` servo BECs. Popular `MINI560` buck modules (`JW5068A`) top out at `20 V` max (`23 V` abs max) and fail catastrophically on `6S`/`24 V` droid packs, requiring a verified `30–36 V` buck module alongside diode isolation for safe live USB laptop connection.
5. **Eliminating Frozen-Stick Runaways (`End-to-End Failsafe`)**:
   - On C2B5's prior direct Xbox BLE setup, BLE link drops in convention crowds kept the droid driving forward for up to `4–5 seconds` because the default BLE Supervision Timeout kept `isConnected() == true` while `KernelApp` polled cached stick values. With two wireless hops (`Gamepad <-> R2Mote Lite` and `R2Mote Lite <-> R2Mote RX`), both hops must independently refuse stale inputs and enforce a sub-`250 ms` cutoff.

## Decision

1. **Unified Classic `ESP32-WROOM-32E` Host MCU on `R2Mote RX`**:
   - Standardize **R2Mote RX** on **`ESP32-WROOM-32E`** (`ECO V3`, `4 MB` `min_spiffs.csv` primary on Stage 1 `25.40 mm` 38-pin DevKits with `WROVER` banned, scaling to `8 MB` `ESP32-WROOM-32E-N8` `default_8MB.csv` in Stage 2 PCBA, Bluetooth stack omitted at compile time per [ADR 0003](./0003-static-web-flasher-nvs-split-and-button-ota-workflow.md)).
   - Hardware peripheral allocation:
     - `UART0`: USB bridge (`esptool-js`, live WebSerial NVS configurator, and ELRS sub-module passthrough wizard);
     - `UART1`: `420,000` baud full-duplex `3.3 V` CRSF link to the 4-pin ExpressLRS v4 receiver (`22 × 14 mm` keepout, supporting single-antenna `RP1`/`RP2` or dual-antenna Diversity `RP3 V2`/`XR1` modules per [ADR 0001](./0001-24ghz-stock-elrs-v4-full-res-and-crsf-telemetry.md));
     - `UART2`: Multi-protocol Droid Serial port (using native ESP32 GPIO matrix `UART_SIGNAL_TXD_INV` when `SBUS` is selected, requiring zero external inverter transistors);
     - `TWAI`: Onboard `3.3 V` CAN transceiver (`SN65HVD230DR`) with bidirectional CAN TVS ESD protection (`PESD1CAN`);
     - `I2C` + `VSPI`: Shared optional display footprints;
     - `MCPWM` / `LEDC`: 4 hardware-timed `50 Hz` servo/ESC `PWM` outputs.

2. **Daisy-Chain CAN Bus Interface (Tier 1 MVP — `125k–1M` NVS Bitrate, `120 Ω` Jumper, Decimated Publish Rate)**:
   - Route **two parallel unpopulated `4-pin 2.54 mm` through-hole CAN footprints** (`1: CAN_H`, `2: CAN_L`, `3: GND`, `4: NC`) with adjacent PCB zip-tie strain-relief slots so **R2Mote RX** can sit mid-bus without Y-splices.
   - Include a physical **`120 Ω` termination jumper (`JP_TERM`)** (open for mid-bus drop, closed at physical bus end).
   - Configure CAN bitrate (`125 kbps` default for C2B5's current transitional bus, `250 kbps`, `500 kbps` C2B5 target, `1 Mbps`) and output frame rate (`50 Hz` default on C2B5 or `100 Hz` + immediate button-edge frames, never raw `333 Hz`) in `NVS`.

3. **Multi-Protocol Droid Serial Port & Isolated `4× PWM` Footprints (Tier 1 PCB Footprints, Tier 2 Firmware Drivers)**:
   - Expose **1 universal unpopulated `4-pin 2.54 mm` Droid Serial footprint** (`1: GND`, `2: NC/IO_REF`, `3: TX`, `4: RX`) on the Stage 1 PCB from Day 1, using `220 Ω` series protection on `DROID_TX` (`GPIO32`) and a **reverse-blocking Schottky diode (`BAT54` / `1N5819WS`, cathode toward the external `RX` pin, anode to `GPIO39` pulled up to `3V3_CARRIER` via `10 kΩ`)** on `DROID_RX` so `5 V` Arduino Mega TX lines never inject current into `3V3_CARRIER`.
   - Deliver the NVS-selectable Serial and PWM firmware drivers in **Tier 2**:
     1. **`R2Mote Framed UART` (Default Bidirectional Serial API, `115,200` or `420,000` baud, `CRC8`)**: Encapsulates all ExpressLRS/CRSF transport details inside **R2Mote**, emitting clean pre-decoded controller frames and ingesting compact **Droid Telemetry** frames via `R2MoteDroid` ([ADR 0006](./0006-r2mote-droid-client-library-and-c2b5-can-integration.md)).
     2. **`SBUS` (`100,000` baud `8E2`, hardware-inverted TX)**: Unidirectional 16-channel RC stream with native byte-23 `failsafe` and `frame_lost` flags for Sabertooth/SyRen, Pololu Maestro, and Kyber controllers.
     3. **`IBUS` (`115,200` baud `8N1`, non-inverted TX)**: Unidirectional 14-channel FlySky stream for Arduino Mega / Padawan / SHADOW controllers.
     4. **`CRSF Passthrough` (`420,000` baud bidirectional)**: Raw CRSF RC + telemetry frames for ArduPilot/rover flight controllers.
   - Expose **4 unpopulated `3-pin 2.54 mm` PWM footprints (`CH1–CH4`: `1: GND`, `2: V_PWM`, `3: SIG`)** with `10 kΩ` pull-downs (`No Pulses` at reset) and `220 Ω` series resistors (`5 V` `74HCT125` buffer in Stage 2 PCBA). **`V_PWM` center pins are bussed together and strictly isolated from the board's logic `5 V` rail** so external servo BECs never brown out the RF receiver.

4. **Shared Unpopulated `2.54 mm` Display Footprints (`4-Pin I2C` + `8-Pin SPI`) on Both Boards**:
   - Standardize **both `R2Mote Lite` and `R2Mote RX`** on **two unpopulated `2.54 mm` through-hole display footprints** (builders swap pins `1`/`2` in their cable plug if using reversed-polarity Chinese OLED clones), selected at runtime in `NVS`:
     - **4-Pin `I2C` Footprint**: `1: GND` · `2: 3V3` · `3: SCL` · `4: SDA` (`0.91"` / `0.96" SSD1306` / `2.42" SSD1309` OLEDs).
     - **8-Pin `SPI` Footprint**: `1: GND` · `2: 3V3` · `3: SCK` · `4: MOSI` · `5: RES` · `6: DC` · `7: CS` · `8: BLK` (`0.96"`–`1.8"` `ST7789` / `ST7735` IPS TFTs).

5. **Dual Protected Droid Power Input (`7–30 V` Verified `30 V+` Buck + `5 V BEC`) & Live USB Isolation**:
   - Provide a **wide DC `VIN` input (`7–30 V`, covering `12 V` and `6S` `24 V` `25.2–29.2 V` rails)** using a **genuine `>= 30–36 V`-rated fixed `5 V` synchronous buck module** (`Matek Micro BEC 6-30V` or `Pololu D24V22F5` in Stage 1, migrating to TI `LMR51430` / `TPS54331` in Stage 2 PCBA—explicitly banning `20 V`-max `MINI560` modules per [ADR 0007](./0007-stage1-carrier-board-pinout-power-bom-and-pcb-layout.md)), preceded by `SMBJ30A` TVS + `>= 40 V` P-MOSFET reverse-polarity protection, alongside a **direct `5 V BEC` input**.
   - Isolate `+5V_BUCK`, `+5V_BEC`, and DevKit `EXT_5V` via Schottky ORing ahead of a **true low-dropout `3.3 V` LDO** (`HT7833` / `XC6220`, never `AMS1117-3.3`) + `3.3 V` ideal diode (`LM66100` / `MAX40200`)—allowing live USB WebSerial diagnostics while `12 V`/`24 V` droid batteries remain ON.

6. **Deterministic Two-Hop `End-to-End Failsafe` (`< 250 ms` — Tier 1 MVP) & Anti-Lurch Recovery**:
   - **Hop 1 (`Gamepad -> R2Mote Lite`)**: Validate fresh incoming HID/USB packet timestamps rather than polling cached state; on gamepad disconnect, power-off, or packet stall, **R2Mote Lite** immediately sets `CRSF_CHANNELS_STATUS_ARMED = 0` and zeroes motion channels.
   - **Hop 2 (`R2Mote Lite -> R2Mote RX`)**: Configure the ExpressLRS v4 RX sub-module to **`No Pulses`** failsafe mode so RF link loss halts `0x16` frames immediately; **R2Mote RX** enters **Failsafe** within **`250 ms`** (configurable `150–1,000 ms` in NVS) of missing valid armed frames or receiving `armed == 0`.
   - **Safe-Stop & Anti-Lurch Re-Arming**: Failsafe outputs neutral sticks, `0` triggers/buttons, explicit `failsafe = 1` status bits on `CAN` / `R2Mote Framed UART` / `SBUS`, and `No Pulses` on `PWM` (with per-output NVS failsafe presets in **R2Mote Web Flasher**). Upon link recovery, **R2Mote RX** holds motion outputs at neutral until drive/dome sticks remain inside neutral deadzone for `200 ms` continuously.

## Consequences

- **Positive**: 100% MCU and DevKit homogeneity across **R2Mote Lite** and **R2Mote RX**; safe `24 V` (`6S`) operation via verified `30–36 V` buck modules; safe `5 V` Arduino Mega UART interfacing via reverse-blocking Schottky conditioning; fast Tier 1 path to convention-ready C2B5 CAN driving with all Tier 2 community footprints already on the PCB; deterministic `< 250 ms` **End-to-End Failsafe**.
- **Negative / Trade-offs**: Standalone `R2Mote Framed UART`, `SBUS`, `IBUS`, and `4× PWM` firmware drivers ship in Tier 2 after C2B5 CAN MVP validation; external `5 V` servo BEC power remains required on `V_PWM` when driving standalone PWM servos.
