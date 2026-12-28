# ADR 0006: Stage 1 Carrier Board Unified GPIO Pinouts, Power/ESD Topologies, BOM, PCB Dimensions, and EasyEDA Pro Workflow

- **Status**: Accepted
- **Date**: 2026-12-28
- **Deciders**: Romain Prevot
- **Context Ticket**: [Finalize Stage 1 Carrier Board GPIO pinouts, power/ESD schematics, BOM, and PCB mechanical dimensions](https://github.com/GhostAutomation/R2Mote/issues/10)
- **Related ADRs**: [ADR 0001](./0001-24ghz-stock-elrs-v4-full-res-and-crsf-telemetry.md), [ADR 0002](./0002-r2mote-lite-esp32-optional-max3421e-and-dual-1s-power.md), [ADR 0003](./0003-static-web-flasher-nvs-split-and-button-ota-workflow.md), [ADR 0004](./0004-r2mote-rx-interfaces-shared-display-footprints-and-end-to-end-failsafe.md), [ADR 0005](./0005-crsf-0x80-droid-telemetry-schema-lookup-and-osd-editor.md)

## Context

With the radio stack ([ADR 0001](./0001-24ghz-stock-elrs-v4-full-res-and-crsf-telemetry.md)), **R2Mote Lite** host/USB/battery architecture ([ADR 0002](./0002-r2mote-lite-esp32-optional-max3421e-and-dual-1s-power.md)), **R2Mote Web Flasher** / `NVS` split ([ADR 0003](./0003-static-web-flasher-nvs-split-and-button-ota-workflow.md)), **R2Mote RX** bus/display/failsafe design ([ADR 0004](./0004-r2mote-rx-interfaces-shared-display-footprints-and-end-to-end-failsafe.md)), and CRSF `0x80` **Droid Telemetry** / OSD engine ([ADR 0005](./0005-crsf-0x80-droid-telemetry-schema-lookup-and-osd-editor.md)) locked, concrete electrical, mechanical, and CAD decisions were needed before generating the Stage 1 **Carrier Board** schematics and PCBs:

1. **ESP32 Silicon Traps & DevKit Footprint Ambiguity**:
   - Classic `ESP32-WROOM-32E-N8` (`No PSRAM`, leaving `GPIO16`/`GPIO17` completely free) exposes several boot and RF traps on 38-pin headers: `GPIO6–11` connect to internal SPI Flash; `GPIO0` and `GPIO2` alter download boot mode if externally pulled the wrong way; `GPIO12` (`MTDI`) switches internal `VDD_SDIO` flash voltage to `1.8 V` (causing an immediate bootloop) if pulled high at reset; `ADC2` channels are locked out whenever Bluetooth or Wi-Fi is active; and input-only `GPIO34–39` omit internal pull-up/pull-down resistors.
   - Marketplace listings mix official `25.40 mm` (`1.0"`) 38-pin `ESP32-DevKitC V4` boards, poorly documented `22.86 mm` (`0.9"`) `NodeMCU-32S` clones, and incompatible `30-pin` DOIT `DevKit V1` boards with a reversed pin order.
2. **Single-USB-C `1S` Power-Path Isolation, `2 A` Boost Headroom, & Missing `GPIO2` LED on Genuine `DevKitC V4`**:
   - Exposing only the `ESP32-DevKitC V4`'s USB-C port on **R2Mote Lite** requires preventing two failure modes: (a) a battery-to-`TP4056` self-charging loop if `+5V_BOOST` feeds back into `EXT_5V`, and (b) linear regulator contention between the Carrier Board `3.3 V` LDO and the DevKit's `AMS1117-3.3` during live WebSerial diagnostics with battery power switched `ON`.
   - While wireless Bluetooth operation draws only `~340 mA` at `5 V`, installing the optional `HW-244` (`MAX3421E`) module and plugging in a depleted PS5 DualSense controller that simultaneously charges and runs **Controller Rumble** raises total `5 V` demand to `~850 mA–1.1 A`. Bench curves for small `1 A–1.5 A` `TPS61023` mini-boosters drop to an `800 mA` ceiling (`78%` efficiency) when the `1S` cell sags to `3.0–3.2 V`, whereas generic `MT3608` boards ship with random `12–24 V` trimpot settings and power-bank ICs (`IP5306`) shut off after `30 s` at light load.
   - Unlike `30-pin` clones, the official Espressif `ESP32-DevKitC V4` has **no programmable `GPIO2` user LED** and wires its sole red power LED (`D1`) exclusively to `EXT_5V`—leaving the DevKit completely dark when powered via `3V3` on battery.
3. **Droid `7–30 V` Transients, Trimpot Vibration Drift, & Industrial CAN ESD on `R2Mote RX`**:
   - Droid `12 V` and `24 V` (`6S` LiPo `25.2 V` / `24 V` LiFePO4 `29.2 V`) harnesses experience regenerative braking voltage spikes and cobblestone vibration that cause miniature potentiometer buck modules (`MP1584`) to drift and overvolt downstream logic.
4. **Pocket Ergonomics, `2.4 GHz` Co-Existence, & CAD-to-PCBA Continuity**:
   - **R2Mote Lite** must separate its `ESP32` Bluetooth PCB antenna from its `100 mW` `2.4 GHz` ELRS T-antenna (`>= 35–40 mm`, cross-polarized) while keeping battery swaps (`18650` or `1S` LiPo pouch) physically isolated from exposed PCB components, and the CAD workflow must transition cleanly from Stage 1 hand-soldered 2-layer JLCPCB boards to Stage 2 JLCPCB PCBA.

## Decision

### 1. Standardized Official `ESP32-DevKitC V4` (`38-Pin`, `25.40 mm` / `1.0"`) Footprint & Unified GPIO Map

- Standardize Stage 1 **Carrier Boards** exclusively on the **official Espressif `ESP32-DevKitC V4` (`ESP32-DevKitC-32E`, `2 × 19` pins, `2.54 mm` pitch, single `25.40 mm` / `1.00"` row-to-row spacing)** with `8 MB` `ESP32-WROOM-32E-N8` primary modules (`4 MB` compatible per [ADR 0003](./0003-static-web-flasher-nvs-split-and-button-ota-workflow.md)). `30-pin` DOIT boards and narrow `0.9"` clones are explicitly excluded from the BOM.
- Lock a **100% unified GPIO allocation (`pins_common.h`)** across **R2Mote Lite** and **R2Mote RX** for every shared peripheral, keeping `GPIO0`, `GPIO1`, `GPIO3`, `GPIO6–11`, and `GPIO12` completely untouched by Carrier Board loads:

| Signal / Net | ESP32 GPIO | Board Scope | Direction & External Conditioning |
| :--- | :--- | :--- | :--- |
| `USB_TXD0` / `USB_RXD0` | `GPIO1` / `GPIO3` | **Shared** | On-DevKit USB-UART (`esptool-js`, WebSerial, ELRS passthrough). Keep `NC` on Carrier PCB. |
| `LED_STATUS` | `GPIO2` | **Shared** | Active-high output -> `2.2 kΩ` (`0805`) -> Green/Blue `0805` LED to `GND` (pull-down nature satisfies `GPIO2` boot strapping). Steady = Ready/Linked, slow blink = Disarmed/Failsafe, fast blink = `PAIR` / `Maintenance Mode`. |
| `ELRS_RX` *(ESP RX <- ELRS TX)* | `GPIO16` | **Shared** | `UART1 RX` (`420,000` baud `CRSF`, `3.3 V`, zero boot-ROM glitch). |
| `ELRS_TX` *(ESP TX -> ELRS RX)* | `GPIO17` | **Shared** | `UART1 TX` (`420,000` baud `CRSF`, `3.3 V`). |
| `I2C_SDA` / `I2C_SCL` | `GPIO21` / `GPIO22` | **Shared** | 4-pin `I2C` Display (`4.7 kΩ` `0805` pull-ups to `3V3_CARRIER`). |
| `SPI_SCK` / `SPI_MISO` / `SPI_MOSI` | `GPIO18` / `GPIO19` / `GPIO23` | **Shared** | Native `VSPI` `IO_MUX` (`8-pin` TFT uses `SCK`/`MOSI`; `MAX3421E` on Lite uses full `SCK`/`MISO`/`MOSI`). |
| `DISP_CS` | `GPIO5` | **Shared** | 8-pin `SPI` Display `CS` (`10 kΩ` pull-up to `3V3_CARRIER` satisfies `GPIO5 = HIGH` strapping and deselects TFT during reset). |
| `DISP_DC` / `DISP_RES` | `GPIO27` / `GPIO33` | **Shared** | 8-pin `SPI` Display Data/Command and Reset outputs. |
| `DISP_BLK` | `GPIO15` | **Shared** | 8-pin `SPI` Display Backlight (`LEDC` PWM dimming/sleep; no pull-down so `MTDO` boots normally). |
| `BTN_BIND_WIFI` | `GPIO35` | **Shared** | Input-only -> `6×6 mm` tactile switch to `GND` with **external `10 kΩ` pull-up** to `3V3_CARRIER` + `100 nF` (`0805`) RC debounce. |
| `ADC_PWR` | `GPIO34` | **Shared** | `ADC1_CH6` (concurrent with BT/Wi-Fi): `100 kΩ / 100 kΩ` + `100 nF` `1S VBAT` divider on **Lite**; `100 kΩ / 10 kΩ` (`11:1`) + `100 nF` + `3.3 V` clamp `VIN_DROID` divider (`rxVin_mV`) on **RX**. |
| `BTN_PAIR` | `GPIO36` (`VP`) | **Lite only** | Input-only -> `6×6 mm` tactile switch to `GND` with **external `10 kΩ` pull-up** + `100 nF` debounce (`short press` = OSD page, `3 s hold` = **Convention Lock** pairing). |
| `MAX_CS` / `MAX_RST` / `MAX_INT` | `GPIO4` / `GPIO32` / `GPIO39` (`VN`) | **Lite only** | Optional `HW-244` (`MAX3421E`): `MAX_CS` (`GPIO4`) and `MAX_INT` (`GPIO39`, input-only) each have **external `10 kΩ` pull-ups** to `3V3_CARRIER`. (`GPIO13, 14, 25, 26` broken out to spare test pads). |
| `CAN_TX` / `CAN_RX` | `GPIO4` / `GPIO36` (`VP`) | **RX only** | `TWAI` controller -> `SN65HVD230DR` (`D` = `GPIO4` with `10 kΩ` pull-up to `3V3_CARRIER` holding bus recessive during reset; `R` = `GPIO36` with `10 kΩ` pull-up). |
| `DROID_TX` / `DROID_RX` | `GPIO32` / `GPIO39` (`VN`) | **RX only** | `UART2` Droid Serial (`DROID_TX` = `GPIO32` via `220 Ω` series, supporting native `UART_SIGNAL_TXD_INV` for `SBUS`; `DROID_RX` = `GPIO39` with `10 kΩ` pull-up to `3V3_CARRIER` + Schottky `5 V` input clamp). |
| `PWM_CH1..CH4` | `GPIO25, 26, 13, 14` | **RX only** | `50 Hz` `LEDC`/`MCPWM` outputs, each with **`10 kΩ` pull-down to `GND`** (`No Pulses` at reset before boot) + **`220 Ω` series protection** (`5 V` `74HCT125` buffer added in Stage 2 PCBA). |

### 2. `R2Mote Lite` Single-USB-C Power Path, P-MOSFET Switch, & `5 V / 2.0 A` Synchronous Boost

- **Single Exposed USB-C Port & Isolated Charging**:
  - Expose only the `ESP32-DevKitC V4` USB-C receptacle through the enclosure. Connect the DevKit's `5V` (`EXT_5V`) pin directly to `TP4056` (`03962A` protected module, internal USB socket unexposed) `IN+` so `1S` CC/CV charging operates whether `SW_PWR` is `OFF` or `ON`.
  - Route `EXT_5V` forward through Schottky diode `D_USB` (`SS24`) into `+5V_SYS` so **R2Mote Web Flasher**'s USB-to-ELRS Serial Passthrough and display testing work from USB power alone even with `SW_PWR = OFF` or no battery installed.
- **Reverse-Polarity Protection, Zero-Wear P-MOSFET Power Switch, & `2.0 A` Fixed Boost**:
  - Wire the parallel `JST-PH 2-pin` (`S2B-PH-K-S`) and through-hole `18650` holder (`Keystone 1042` / `BH-18650-1P`) to `TP4056 B+/B-` through ideal P-MOSFET `Q_REV` (`AO3401A`, `SOT-23`).
  - Use slide switch `SW_PWR` (`SS-12D00`) exclusively to pull the **gate** of high-side load P-MOSFET `Q_SW` (`AO3401A`, `4 A`, `100 kΩ` gate-source pull-up) to `GND`, keeping full battery current out of mechanical switch contacts.
  - Step `VBAT_SW` (`3.0–4.2 V`) up to regulated **`+5V_BOOST` (`5.0 V @ 2.0 A` continuous / `2.5 A` peak)** using an FPV-grade fixed synchronous `1S` boost BEC module (**`Matek VB2A5V`** or `Pololu U3V40F5`, `27 × 15 × 3 mm`, 3-pin `VIN, GND, 5V`, `> 90%` efficiency, zero trimpot, zero powerbank auto-shutoff; migrating to an integrated **TI `TPS61022` / `TPS61088`** synchronous boost in Stage 2 PCBA).
- **Protected `HW-244` `VBUS` & Contention-Free `3.3 V` Rail**:
  - Feed the optional `HW-244` (`MAX3421E`) `5 V VBUS` pad from `+5V_BOOST` through a **`750 mA` `0805` resettable `PPTC` fuse** + `100 µF` decoupling capacitor in Stage 1 (migrating to an active `SY6280AAC` `C55136` current-limiting USB switch in Stage 2 PCBA) so a shorted USB cable or hungry wired gamepad never browns out the ELRS radio.
  - Feed `+5V_BOOST` through Schottky diode `D_BOOST` (`SS24`) into `+5V_SYS` (blocking backfeed into `EXT_5V` / `TP4056 IN+`). `+5V_SYS` supplies the `4-pin` ELRS header (`+5V`) and a dedicated Carrier **`3.3 V` LDO** (`>= 800 mA`, `AMS1117-3.3` `C6186` / `HT7833` `C50936` / `XC6220`), which powers `3V3_CARRIER` (`I2C`/`SPI` displays, `HW-244 3V3`) and feeds the DevKit `3V3` pin through an **ideal diode (`LM66100DCKR` `C2869734` or `MAX40200AUK+T` `SOT-23-5`)**—guaranteeing safe live WebSerial connection while battery power is `ON`.

### 3. `R2Mote RX` `7–30 V` / `5 V BEC` Power, USB-C ORing, & Industrial CAN Stage

- **Inductive-Spike, Reverse-Polarity, & Vibration-Proof `5 V` Buck**:
  - Protect `VIN` (`7–30 V`) with unidirectional TVS diode **`SMBJ30A`** (`600 W` spike clamp) followed by a **`>= 40 V` P-MOSFET** (`DMP4025L` / `FDD4141`, protected by a `12 V` `BZT52C12` gate-source Zener clamp + `47 kΩ` resistor so `24–30 V` rails never exceed `V_GS(max)`).
  - Regulate `VIN_PROT` to `+5V_BUCK` using a **solder-jumper fixed `MINI560 5V` synchronous buck module** (`30 × 18 mm`, `5.0 V @ 2.5–3 A`, `> 92%` efficiency, zero vibration-prone potentiometer; migrating to an integrated `LMR51430` / `TPS54331` buck IC in Stage 2 PCBA).
- **Triple-Source Diode ORing (`VIN` Buck / `5V_BEC` / `USB-C`)**:
  - Combine `+5V_BUCK`, direct `+5V_BEC`, and DevKit `EXT_5V` (`USB-C`) via **`SS24` (`2 A, 40 V`) Schottky diodes** onto `+5V_SYS` (feeding the `4-pin` ELRS header and Carrier `3.3 V` LDO -> ideal diode -> DevKit `3V3`), allowing live laptop WebSerial diagnostics while `12 V`/`24 V` droid batteries remain energized with zero backfeed.
- **On-Board `3.3 V` CAN Transceiver & ESD Protection**:
  - Populate **`SN65HVD230DR` (`SOIC-8`, `LCSC C12084`, `RS` pin tied to `GND` via `0–10 kΩ` `0805` for high-speed/slope control + `100 nF` bypass)** and **`PESD1CAN` (`SOT-23-3`, `LCSC C38838`, `24 V` automotive bidirectional CAN TVS)** directly on the Stage 1 **Carrier Board**, flanked by the `JP_TERM` (`120 Ω` `0805`) jumper across the `2× 4-pin` daisy-chain headers.

### 4. Stage 1 Carrier Board BOM & Stage 2 JLCPCB PCBA Upgrade Path

| Subsystem | Stage 1 Carrier Board Part (Hand-Soldered) | Package / Footprint | Verified LCSC / Ref | Stage 2 JLCPCB PCBA Equivalent |
| :--- | :--- | :--- | :--- | :--- |
| **Host MCU** | Official Espressif `ESP32-DevKitC V4` (`ESP32-WROOM-32E-N8`, `38p`) | `2× 1×19` female sockets (`25.40 mm` / `1.0"` spacing) | `ESP32-DevKitC-32E` | Bare `ESP32-WROOM-32E-N8` SMD + `CH343P` / `CP2102N` + `16p` USB-C |
| **ELRS 2.4 GHz Radio** | `RadioMaster RP1` / `RP3 V2` / `XR1` (`Internal RX_AS_TX` on Lite, `RX` on RX) | `1×4` `2.54 mm` header (`GND, +5V, TX, RX`, `22 × 14 mm` keepout) | Off-the-shelf module | Castellated `XR1`/`RP1` or SMD `ESP32-C3` + `E28-2G4M12S` |
| **Optional USB Host (Lite)** | `HW-244` Mini USB Host Shield 2.0 (`MAX3421E`, `3.3 V VBUS` jumper cut) | Unpopulated `2×12` `2.54 mm` (`15.24 mm` row pitch) | `HW-244` | SMD `MAX3421EEHJ+` (`TQFP-32`) + female `USB-A` |
| **1S Charger (Lite)** | `TP4056` module w/ `DW01A` protection (`03962A`, internal USB unused) | `4` THT corner pads (`IN+, IN-, B+, B-`) | `03962A` module | SMD `TP4056` (`ESOP-8`) + `DW01A` + `FS8205A` |
| **1S -> 5V Boost (Lite)** | `Matek VB2A5V` (or `Pololu U3V40F5`) `5.0 V / 2.0 A` sync boost BEC | `3-pin` `2.54 mm` (`VIN, GND, 5V`, `27 × 15 mm`) | `Matek VB2A5V` | SMD TI `TPS61022RWUR` (`VQFN-7`) or `TPS61088` |
| **USB-A VBUS Limit (Lite)** | `750 mA` `0805` Resettable `PPTC` Fuse + `100 µF` cap | `0805` + `0805`/`1206` | `0805L075ULYR` | SMD Silergy `SY6280AAC` (`SOT-23-5`, `C55136`) |
| **1S Reverse / Switch (Lite)** | `2× AO3401A` P-MOSFETs + `SS-12D00` gate slide switch | `SOT-23-3` + THT `SS-12D00` | `C20917` / `C347476` | Same (`AO3401A` `C20917` + SMD/THT slide switch) |
| **7–30V Buck & Prot. (RX)** | `SMBJ30A` TVS + `>= 40V` P-MOSFET (`DMP4025L` + `12V` Zener) + fixed `MINI560 5V` | `SMB` + `SOT-23`/`SO-8` + `4-pad` `30 × 18 mm` | `MINI560 5V` | SMD TI `LMR51430` / `TPS54331` buck + `SMBJ30A` |
| **Rail ORing & 3.3V LDO** | `SS24` (`5V` ORing) + `AMS1117-3.3` / `HT7833` + Ideal Diode (`LM66100` / `MAX40200`) | `SMA` + `SOT-223`/`SOT-89` + `SC-70-6`/`SOT-23-5` | `C6186` / `C50936` / `C2869734` | Same SMD power-tree ICs |
| **CAN Bus & ESD (RX)** | `SN65HVD230DR` (`3.3 V`) + `PESD1CAN` + `120 Ω` `JP_TERM` | `SOIC-8` + `SOT-23-3` + `2p` `2.54 mm` jumper | `C12084` + `C38838` | Same (`C12084` + `C38838`) |
| **PWM / Serial / UI** | `0805` passives (`220 Ω`, `2.2 kΩ`, `4.7 kΩ`, `10 kΩ`, `100 kΩ`, `100 nF`), `0805` LED (`GPIO2`), `6×6 mm` tact switches, unpopulated `2.54 mm` headers | `0805` + THT `6×6 mm` + THT `2.54 mm` | Standard JLCPCB `0805` | Same + `74HCT125` (`5 V` PWM buffer on RX) |

### 5. Mechanical PCB Dimensions, Antenna Keepouts, & `EasyEDA Pro` CAD Workflow

Both PCBs use standard **2-layer `1.6 mm` FR4 (`HASL` / `ENIG`) within JLCPCB's `<= 100 × 100 mm` promotional envelope** with `R = 3.0 mm` rounded corners and `4× M3` (`Ø 3.2 mm` drill, `Ø 6.2 mm` courtyard) corner mounting holes inset **`3.5 mm`** from board edges:

1. **`R2Mote Lite` Carrier Board (`85.0 × 54.0 mm`, `78.0 × 47.0 mm` `M3` hole grid — Double-Sided Functional Split)**:
   - **Top Side (`F.Cu` — Electronics Bay)**:
     - *Left Zone*: `ESP32-DevKitC V4` oriented vertically with its **USB-C port flush on the Bottom edge (`Y = 0`)** and its **`ESP32-WROOM-32E` PCB antenna overhanging a copper-free `F.Cu`/`B.Cu` cutout at the Top-Left corner (`Y = 54 mm`)**.
     - *Bottom-Right Zone*: `4-pin` ELRS module (`22 × 14 mm` keepout) with its `2.4 GHz` dipole T-antenna routed **orthogonally (`90°` cross-polarized) along the Right/Bottom-Right PETG enclosure wall**, achieving **`~55–60 mm` physical separation** (`> 35–40 mm` minimum) from the ESP32 Bluetooth antenna.
     - *Top-Right & Center Zone*: Unpopulated `HW-244` footprint with female **USB-A flush on the Top edge (`Y = 54 mm`)**; unpopulated **`4-pin I2C` + `8-pin SPI` display headers** centered beneath the top lid window; `PAIR`, `BIND / WIFI`, `SW_PWR`, `GPIO2` status LED, and `TP4056` charge-LED light-pipe window aligned along the accessible edge.
   - **Bottom Side (`B.Cu` — Isolated Snap-Hatch Battery Bay)**:
     - Dedicated exclusively to the `77.0 × 21.0 mm` through-hole `18650` holder footprint and parallel right-angle `JST-PH 2-pin` (`S2B-PH-K-S`) LiPo connector—ensuring field battery swaps at conventions never expose electronics or wiring.

2. **`R2Mote RX` Carrier Board (`72.0 × 50.0 mm`, `65.0 × 43.0 mm` `M3` hole grid — Single-Sided Top Layout)**:
   - *Bottom/Front Harness Edge*: Groups `VIN (7–30 V)`, `5V_BEC`, `2× 4-pin CAN` daisy-chain headers flanked by **`4.0 × 1.8 mm` oval PCB zip-tie strain-relief slots** (preventing harness walk-out under droid vibration), `4-pin` Droid Serial, and `4× 3-pin PWM` (`CH1–CH4`).
   - *Left Edge*: `ESP32-DevKitC V4` USB-C port flush for pit-table WebSerial diagnostics, adjacent to `BIND / WIFI` (`GPIO35`) and `LED_STATUS` (`GPIO2`).
   - *Top-Right RF Edge*: `4-pin` ELRS receiver (`22 × 14 mm` keepout) isolated away from the `MINI560` switching inductor and CAN harness, with enclosure exit slots for single or dual Diversity coax pigtails.

3. **Target EDA Tool & Automated Starter Generation (`EasyEDA Pro` via Native `KiCad` Project Import)**:
   - Standardize PCB layout, LCSC part binding, DRC, and future Stage 2 JLCPCB PCBA assembly exports on **`EasyEDA Pro`**.
   - Because `.epro` archives depend on cloud-internal symbol UUIDs whereas **EasyEDA Pro** natively imports ASCII KiCad archives (`File -> Import -> KiCad`), generate deterministic Python-built **KiCad starter `.zip` archives** (`r2mote-lite-carrier` and `r2mote-rx-carrier`: `.kicad_pro`, net-labeled `.kicad_sch` with `LCSC` `Cxxxxxx` fields, exact mechanical `.kicad_pcb` outlines, `M3` holes, strain-relief cutouts, antenna keepouts, placed footprints, and connected ratsnests) ready for one-click import, routing, and DRC inside **EasyEDA Pro**.

## Consequences

- **Positive**: Zero firmware `#ifdef` divergence across shared buses (`pins_common.h`), zero ESP32 boot/ADC2 silicon traps, genuine single-USB-C operation on **R2Mote Lite** with live WebSerial support and full `2.0 A` (`2.5 A` peak) `5 V` headroom for wired gamepads, clear `GPIO2` visual feedback on official `DevKitC V4` boards, vibration-immune fixed-voltage regulators on both boards, isolated tool-free battery bay inside JLCPCB's `$2` `100 × 100 mm` tier, and a scripted KiCad-to-EasyEDA Pro starter pipeline carrying verified LCSC part numbers straight toward Stage 2 PCBA.
- **Negative / Trade-offs**: Builders must source standard `1.0"` (`25.40 mm`) `38-pin` `ESP32-DevKitC V4` boards rather than `30-pin` DOIT or `0.9"` `NodeMCU-32S` variants; imported starter PCBs still require visual trace routing (manual or EasyEDA Pro autorouter) and final interactive ERC/DRC sign-off inside **EasyEDA Pro** prior to Gerber fabrication.
