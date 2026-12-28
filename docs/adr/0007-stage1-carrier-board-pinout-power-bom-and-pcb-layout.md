# ADR 0007: Stage 1 Carrier Board Unified GPIO Pinouts, Power/ESD Topologies, BOM, PCB Dimensions, and EasyEDA Pro Workflow

- **Status**: Accepted (Renumbered from duplicate `0006` and amended 2026-12-28 following primary-source datasheet & schematic audit)
- **Date**: 2026-12-28
- **Deciders**: Romain Prevot
- **Context Ticket**: [Finalize Stage 1 Carrier Board GPIO pinouts, power/ESD schematics, BOM, and PCB mechanical dimensions](https://github.com/GhostAutomation/R2Mote/issues/10)
- **Related ADRs**: [ADR 0001](./0001-24ghz-stock-elrs-v4-full-res-and-crsf-telemetry.md), [ADR 0002](./0002-r2mote-lite-esp32-optional-max3421e-and-dual-1s-power.md), [ADR 0003](./0003-static-web-flasher-nvs-split-and-button-ota-workflow.md), [ADR 0004](./0004-r2mote-rx-interfaces-shared-display-footprints-and-end-to-end-failsafe.md), [ADR 0005](./0005-crsf-0x80-droid-telemetry-schema-lookup-and-osd-editor.md), [ADR 0006](./0006-r2mote-droid-client-library-and-c2b5-can-integration.md)

## Context

With the radio stack ([ADR 0001](./0001-24ghz-stock-elrs-v4-full-res-and-crsf-telemetry.md)), **R2Mote Lite** host/USB/battery architecture ([ADR 0002](./0002-r2mote-lite-esp32-optional-max3421e-and-dual-1s-power.md)), **R2Mote Web Flasher** / `NVS` split ([ADR 0003](./0003-static-web-flasher-nvs-split-and-button-ota-workflow.md)), **R2Mote RX** bus/display/failsafe design ([ADR 0004](./0004-r2mote-rx-interfaces-shared-display-footprints-and-end-to-end-failsafe.md)), CRSF `0x80` **Droid Telemetry** / OSD engine ([ADR 0005](./0005-crsf-0x80-droid-telemetry-schema-lookup-and-osd-editor.md)), and C2B5 CAN integration ([ADR 0006](./0006-r2mote-droid-client-library-and-c2b5-can-integration.md)) settled, primary-source verification of component datasheets and distributor catalogs highlighted four critical electrical and mechanical constraints for the Stage 1 **Carrier Boards**:

1. **ESP32 Silicon Traps, DevKit Catalog Reality (`Micro-USB` vs `USB-C`, `4 MB` vs `WROVER` `GPIO16/17`), & Mechanical Clearance**:
   - Classic `ESP32-WROOM-32E` (`No PSRAM`, leaving `GPIO16`/`GPIO17` completely free) exposes boot/ADC traps on 38-pin headers: `GPIO6–11` connect to internal SPI Flash; `GPIO0` and `GPIO2` affect boot mode; `GPIO12` (`MTDI`) forces `1.8 V` flash brownout if pulled high at reset; `ADC2` is unavailable when Bluetooth/Wi-Fi is active; and input-only `GPIO34–39` lack internal pull-ups.
   - Distributor verification (Espressif / Mouser / DigiKey) shows that genuine Espressif `ESP32-DevKitC-32E` (`54.4 × 27.9 mm`, `25.40 mm` / `1.0"` row spacing) ships with **Micro-USB** and **`4 MB` Flash**, whereas the stocked `8 MB` official `ESP32-DevKitC-VE` mounts an `ESP32-WROVER-E` module whose internal PSRAM occupies **`GPIO16` and `GPIO17`**, breaking `ELRS_RX` / `ELRS_TX`. Meanwhile, `25.40 mm` (`1.0"`) 38-pin `ESP32-WROOM-32` USB-C DevKit clones provide native USB-C and `4 MB` Flash with `GPIO16`/`GPIO17` free, and genuine `DevKitC V4` omits a `GPIO2` user LED.
2. **True `1S` `TP4056` Load-Sharing, Low-Dropout `3.3 V` Regulation, & `5.5 V`-Tolerant `5 V` Boost on `R2Mote Lite`**:
   - On `ESP32-DevKitC` boards, USB `VBUS` passes through an onboard Schottky (`BAT760`), dropping `EXT_5V` to `~4.65 V`. Naive dual-Schottky ORing between `EXT_5V` (`~4.25–4.35 V` after a second diode) and `+5V_BOOST` (`~4.65–4.70 V` after a diode) causes the battery boost converter to win even when USB is plugged in—drawing `550 mA–1.8 A` through `TP4056` (`> 100 mA` `C/10` cutoff) so LiPo charging **never terminates**, while browning out high-dropout `AMS1117-3.3` regulators (`V_drop >= 1.1–1.2 V`) on USB-only power.
   - Placing a passive grounded-gate P-MOSFET between `TP4056 B+` (`+4.2 V`) and the cell turns the MOSFET `ON` (`V_GS = -4.2 V`) whenever USB is connected, causing a hard short into a reversed `18650`, while populating both `18650` and `JST-PH` connectors simultaneously risks cross-battery discharge and reversed `JST-PH` LiPo polarity. Furthermore, the discontinued `Matek VB2A5V` booster fails if fed `> 4.5 V`.
3. **True `30 V+` Synchronous Buck Rating & Industrial CAN ESD on `R2Mote RX`**:
   - Common `MINI560 5V` buck modules (`JW5068A` IC) carry a **`20 V` maximum operating input (`23 V` absolute maximum)** and fail catastrophically on `24 V` / `6S` (`25.2–29.2 V`) droid batteries. Because servo power is isolated onto `V_PWM`, **R2Mote RX** logic + ELRS draw `< 300 mA`, allowing compact fixed `5 V` FPV/robotics buck modules genuinely rated for `30–36 V` continuous input (`Matek Micro BEC 6-30V` or `Pololu D24V22F5`).
4. **Sufficient Mechanical Margin (`90 × 60 mm` vs `85 × 54 mm`) & CAD-to-PCBA Continuity**:
   - A `54.4 mm`-tall `ESP32-DevKitC` overhangs a `54.0 mm` board, and a `77.0 × 21.0 mm` rear `18650` holder collides with `M3` corner standoffs on an `85 mm`-wide board (`71.8 mm` clear between `Ø 6.2 mm` standoff courtyards). Expanding **R2Mote Lite** to **`90.0 × 60.0 mm`** stays well inside JLCPCB's `$2` `<= 100 × 100 mm` promotional tier while eliminating all mechanical collisions.

## Decision

### 1. Standardized `25.40 mm` (`1.0"`) `38-Pin` `WROOM-32` (`4 MB`, No PSRAM) Footprint & Unified GPIO Map

- Standardize Stage 1 **Carrier Boards** on the **`25.40 mm` (`1.00"`) `2 × 19` (`38-pin`, `2.54 mm` pitch) `ESP32-WROOM-32E` / `WROOM-32` (`4 MB` Flash, No PSRAM)** socket footprint:
  - **Recommended Stage 1 Module**: `38-pin` USB-C `ESP32-WROOM-32` DevKitC-pinout board (`25.40 mm` row spacing verified before soldering) for native USB-C enclosure alignment, or genuine Espressif **`ESP32-DevKitC-32E`** (`4 MB`, Micro-USB, accommodated via a wider USB enclosure port cutout).
  - **Explicitly Banned DevKits**: **`ESP32-WROVER` / `ESP32-DevKitC-VE` (`PSRAM` occupies `GPIO16`/`GPIO17`)**, `30-pin` DOIT boards, and narrow `0.9"` (`22.86 mm`) boards without verified pinouts.
  - **Stage 2 JLCPCB PCBA**: Upgrades directly to bare SMD **`ESP32-WROOM-32E-N8` (`8 MB` Flash)** + 16-pin USB-C + `CH343P` / `CP2102N`.
- Route **all Tier 1 and Tier 2 footprints** on the Stage 1 copper from Day 1 under a **100% unified GPIO allocation (`pins_common.h`)**, keeping `GPIO0`, `GPIO1`, `GPIO3`, `GPIO6–11`, and `GPIO12` completely untouched:

| Signal / Net | ESP32 GPIO | Board Scope | Direction & External Conditioning |
| :--- | :--- | :--- | :--- |
| `USB_TXD0` / `USB_RXD0` | `GPIO1` / `GPIO3` | **Shared** | On-DevKit USB-UART (`esptool-js`, WebSerial, ELRS passthrough). Keep `NC` on Carrier PCB. |
| `LED_STATUS` | `GPIO2` | **Shared** | Active-high output -> `2.2 kΩ` (`0805`) -> Green/Blue `0805` LED to `GND` (satisfies `GPIO2` boot strapping and compensates for `DevKitC V4` lacking a `GPIO2` LED). |
| `ELRS_RX` *(ESP RX <- ELRS TX)* | `GPIO16` | **Shared** | `UART1 RX` (`420,000` baud `CRSF`, `3.3 V`, zero boot-ROM glitch; `WROVER` banned). |
| `ELRS_TX` *(ESP TX -> ELRS RX)* | `GPIO17` | **Shared** | `UART1 TX` (`420,000` baud `CRSF`, `3.3 V`), plus unpopulated 2-pad `JP_ELRS_BOOT` jumper to `GND` near the **R2Mote Lite** ELRS header for wired bootloader recovery. |
| `I2C_SDA` / `I2C_SCL` | `GPIO21` / `GPIO22` | **Shared** | 4-pin `I2C` Display (`4.7 kΩ` `0805` pull-ups to `3V3_CARRIER`). |
| `SPI_SCK` / `SPI_MISO` / `SPI_MOSI` | `GPIO18` / `GPIO19` / `GPIO23` | **Shared** | Native `VSPI` `IO_MUX` (`8-pin` TFT uses `SCK`/`MOSI`; `MAX3421E` on Lite uses full `SCK`/`MISO`/`MOSI`). |
| `DISP_CS` | `GPIO5` | **Shared** | 8-pin `SPI` Display `CS` (`10 kΩ` pull-up to `3V3_CARRIER` satisfies `GPIO5 = HIGH` strapping and deselects TFT during reset). |
| `DISP_DC` / `DISP_RES` | `GPIO27` / `GPIO33` | **Shared** | 8-pin `SPI` Display Data/Command and Reset outputs. |
| `DISP_BLK` | `GPIO15` | **Shared** | 8-pin `SPI` Display Backlight (`LEDC` PWM dimming/sleep; no pull-down so `MTDO` boots normally). |
| `BTN_BIND_WIFI` | `GPIO35` | **Shared** | Input-only -> `6×6 mm` tactile switch to `GND` with **external `10 kΩ` pull-up** to `3V3_CARRIER` + `100 nF` (`0805`) RC debounce. |
| `ADC_PWR` | `GPIO34` | **Shared** | `ADC1_CH6` (concurrent with BT/Wi-Fi): `100 kΩ / 100 kΩ` + `100 nF` `1S VBAT` divider on **Lite**; `100 kΩ / 10 kΩ` (`11:1`) + `100 nF` + `3.3 V` clamp `VIN_DROID` divider (`rxVin_mV`) on **RX**. |
| `BTN_PAIR` | `GPIO36` (`VP`) | **Lite only** | Input-only -> `6×6 mm` tactile switch to `GND` with **external `10 kΩ` pull-up** + `100 nF` debounce (`short press` = Tier 2 OSD page, `3 s hold` = **Convention Lock** pairing). |
| `MAX_CS` / `MAX_RST` / `MAX_INT` | `GPIO4` / `GPIO32` / `GPIO39` (`VN`) | **Lite only** | Unpopulated `HW-244` (`MAX3421E`, Tier 2 firmware): `MAX_CS` (`GPIO4`) and `MAX_INT` (`GPIO39`, input-only) each have **external `10 kΩ` pull-ups** to `3V3_CARRIER`. (`GPIO13, 14, 25, 26` broken out to spare test pads). |
| `CAN_TX` / `CAN_RX` | `GPIO4` / `GPIO36` (`VP`) | **RX only** | `TWAI` controller -> `SN65HVD230DR` (`D` = `GPIO4` with `10 kΩ` pull-up to `3V3_CARRIER` holding bus recessive during reset; `R` = `GPIO36` with `10 kΩ` pull-up). |
| `DROID_TX` / `DROID_RX` | `GPIO32` / `GPIO39` (`VN`) | **RX only** | `UART2` Droid Serial (`DROID_TX` = `GPIO32` via `220 Ω` series, supporting native `UART_SIGNAL_TXD_INV` for `SBUS`; `DROID_RX` = `GPIO39` pulled up via `10 kΩ` to `3V3_CARRIER` through a **reverse-blocking Schottky diode `BAT54`/`1N5819WS` with cathode facing the external `RX` header pin** so `5 V` TX sources never inject current into `3V3_CARRIER`). |
| `PWM_CH1..CH4` | `GPIO25, 26, 13, 14` | **RX only** | `50 Hz` `LEDC`/`MCPWM` outputs (Tier 2 firmware), each with **`10 kΩ` pull-down to `GND`** (`No Pulses` at reset before boot) + **`220 Ω` series protection** (`5 V` `74HCT125` buffer added in Stage 2 PCBA). |

### 2. `R2Mote Lite` True `TP4056` Load-Sharing, Single-Populated Battery Rule, `Pololu U3V40F5` Boost, & Low-Dropout `3.3 V` LDO

- **Single Populated Battery Rule & Polarity Safety**:
  - Route footprints in the rear battery bay for **both** a through-hole `18650` holder (`Keystone 1042` / `BH-18650-1P`, clear button-top `+`/`-` orientation markings) and a `JST-PH 2-pin` (`S2B-PH-K-S`) `1S` LiPo connector with prominent `+`/`-` silkscreen legends, **mandating that builders populate ONLY ONE battery connector per board** (never both simultaneously) and verify `JST-PH` lead polarity before first connection. Connect the chosen cell directly to the `DW01A`-protected `TP4056` (`03962A`) `B+/B-` pads (omitting any passive grounded-gate P-MOSFET across `B+`).
- **True AN1149 P-MOSFET + Schottky Load-Sharing (Guaranteed `C/10` Charge Termination)**:
  - Connect DevKit `EXT_5V` (`~4.65 V` when USB is plugged in) to `TP4056 IN+`, a `100 kΩ` pull-down to `GND`, and the **gate** of load-sharing P-MOSFET **`Q_LOAD` (`AO3401A`, `SOT-23`: Drain on `TP4056 OUT+`, Source on `V_MUX`)**, with low-`V_F` Schottky **`D_USB_PRE` (`SS24` / `MBR230LSFT1G`)** from `EXT_5V` to `V_MUX`:
    - **On Battery (`EXT_5V = 0 V`)**: `Q_LOAD` gate sits at `0 V` (`V_GS = -3.7 V`), turning `Q_LOAD` fully `ON` (`R_DS(on) < 50 mΩ`) with negligible drop.
    - **On USB (`EXT_5V ≈ 4.65 V`)**: `D_USB_PRE` biases `V_MUX ≈ 4.35 V` while `Q_LOAD` gate sits at `4.65 V` (`V_GS = +0.30 V > 0`, Drain-to-Source body diode reverse-biased at `<= 4.20 V` vs `4.35 V`), **disconnecting the battery and `TP4056` completely from system load** whether `SW_PWR` is `ON` or `OFF` so `TP4056` always terminates charging cleanly at `100 mA` (`C/10`).
- **Zero-Wear Gate Power Switch, `5.5 V`-Tolerant `Pololu U3V40F5` Boost, & `SW_PWR = OFF` USB Bypass**:
  - Slide switch `SW_PWR` (`SS-12D00`) pulls the gate of high-side P-MOSFET **`Q_SW` (`AO3401A`, `100 kΩ` gate-source pull-up)** to `GND`, feeding `V_MUX` (`3.0–4.35 V`) into a **`Pololu U3V40F5` synchronous `5.0 V` boost regulator** (`1.3–5.5 V` input rated, up to `2.0 A` continuous output, zero trimpot, zero powerbank auto-shutoff—replacing the discontinued `4.5 V`-max `Matek VB2A5V`; migrating to TI **`TPS61022RWUR`** `1.8–5.5 V` in Stage 2 PCBA).
  - Feed optional `HW-244` `5 V VBUS` from `+5V_BOOST` via a **`750 mA` `0805` resettable `PPTC` fuse** + `100 µF` cap (`SY6280AAC` `C55136` in Stage 2 PCBA).
  - Combine `+5V_BOOST` (via `D_BOOST` `SS24`) and `EXT_5V` (via `D_USB_BYP` `SS24`) onto `+5V_SYS` so `esptool-js` ELRS passthrough and WebSerial diagnostics also function with `SW_PWR = OFF` (`+5V_SYS ≈ 4.35 V`).
- **Mandatory Low-Dropout `3.3 V` LDO (`AMS1117-3.3` Banned) & Ideal-Diode Isolation**:
  - Regulate `+5V_SYS` (`4.35–4.70 V`) to `3V3_CARRIER` using a **true low-dropout CMOS LDO (`V_drop < 250–360 mV` at `500–800 mA`, e.g., `XC6220B331MR-G` `LCSC C86534`, `AP2112K-3.3` `C51118`, or `HT7833` `C50936`—explicitly banning `AMS1117-3.3`)**, feeding the DevKit `3V3` pin through an **ideal diode (`LM66100DCKR` `C2869734` or `MAX40200AUK+T`)** for contention-free live USB WebSerial operation.

### 3. `R2Mote RX` Verified `7–30 V` (`30–36 V`-Rated) Buck, USB ORing, & Industrial CAN Stage

- **Inductive-Spike, Reverse-Polarity, & True `30 V+` Fixed `5 V` Buck (`MINI560` Banned)**:
  - Protect `VIN` (`7–30 V`, covering `12 V` and `24 V` `6S` `25.2–29.2 V` droid rails) with unidirectional TVS **`SMBJ30A`** (`600 W`) followed by a **`>= 40 V` P-MOSFET** (`DMP4025L` / `FDD4141`, protected by a `12 V` `BZT52C12` gate-source Zener clamp + `47 kΩ` resistor).
  - Regulate `VIN_PROT` to `+5V_BUCK` using a **verified `30–36 V`-input-rated fixed `5.0 V` synchronous buck module**: **`Matek Micro BEC 6-30V`** (`6–30 V` input, `5.0 V` default without trimpot, `1.5 A` cont / `2.5 A` peak, `10 × 14 mm`) or **`Pololu D24V22F5`** (`5.3–36 V` input, fixed `5.0 V @ 2.5 A`, `17.8 × 12.7 mm`; migrating to TI `LMR51430` / `TPS54331` in Stage 2 PCBA). **`20 V`-max `MINI560` (`JW5068A`) modules are strictly prohibited.**
- **Triple-Source Diode ORing (`VIN` Buck / `5V_BEC` / `USB`) & Low-Dropout `3.3 V` LDO**:
  - Combine `+5V_BUCK`, direct `+5V_BEC`, and DevKit `EXT_5V` via **`SS24` (`2 A, 40 V`) Schottky diodes** onto `+5V_SYS`, feeding the `4-pin` ELRS header and the low-dropout Carrier `3.3 V` LDO (`XC6220B331MR-G` / `HT7833`) -> `LM66100` ideal diode -> DevKit `3V3`.
- **On-Board `3.3 V` CAN Transceiver & ESD Protection**:
  - Populate **`SN65HVD230DR` (`SOIC-8`, `LCSC C12084`, `RS` tied to `GND` via `0–10 kΩ` `0805` + `100 nF` bypass)** and **`PESD1CAN` (`SOT-23-3`, `LCSC C38838`, `24 V` automotive bidirectional CAN TVS)** directly on the Stage 1 **Carrier Board**, flanked by `JP_TERM` (`120 Ω` `0805`) across the `2× 4-pin` daisy-chain headers.

### 4. Stage 1 Carrier Board BOM & Stage 2 JLCPCB PCBA Upgrade Path

| Subsystem | Stage 1 Carrier Board Part (Hand-Soldered) | Package / Footprint | Verified LCSC / Ref | Stage 2 JLCPCB PCBA Equivalent |
| :--- | :--- | :--- | :--- | :--- |
| **Host MCU** | `38-pin` `25.40 mm` `ESP32-WROOM-32` USB-C DevKit or Espressif `ESP32-DevKitC-32E` (`4 MB`, **No `WROVER`**) | `2× 1×19` female sockets (`25.40 mm` / `1.0"` spacing) | `ESP32-DevKitC-32E` / `38p WROOM USB-C` | Bare `ESP32-WROOM-32E-N8` (`8 MB`) SMD + `CH343P` + `16p` USB-C |
| **ELRS 2.4 GHz Radio** | **Lite**: `RadioMaster XR1` or `RP3 V2` (`100 mW`) · **RX**: `XR1` / `RP3 V2` (`100 mW` Div.) or `RP1` / `RP2` (`10 mW`) | `1×4` `2.54 mm` header (`GND, +5V, TX, RX`, `22 × 14 mm` keepout) + `JP_ELRS_BOOT` on Lite | `RadioMaster XR1` / `RP3 V2` | Flat castellated SMD `RadioMaster XR1` or `RP3 V2` module |
| **Optional USB Host (Lite)** | `HW-244` Mini USB Host Shield 2.0 (`MAX3421E`, `3.3 V VBUS` jumper cut; Tier 2 FW) | Unpopulated `2×12` `2.54 mm` (`15.24 mm` row pitch) | `HW-244` | SMD `MAX3421EEHJ+` (`TQFP-32`) + female `USB-A` |
| **1S Charger (Lite)** | `TP4056` module w/ `DW01A` protection (`03962A`, internal USB unused; **1 battery connector populated**) | `4`/`6` THT corner pads (`IN+, IN-, B+, B-, OUT+, OUT-`) | `03962A` module | SMD `TP4056` (`ESOP-8`) + `DW01A` + `FS8205A` |
| **1S -> 5V Boost (Lite)** | `Pololu U3V40F5` (`1.3–5.5 V` in, fixed `5.0 V / 2.0 A` sync boost) | `3-pin` `2.54 mm` (`VIN, GND, VOUT`, `15.2 × 11.4 mm`) | `Pololu #2891` (`U3V40F5`) | SMD TI `TPS61022RWUR` (`VQFN-7`) |
| **USB-A VBUS Limit (Lite)** | `750 mA` `0805` Resettable `PPTC` Fuse + `100 µF` cap | `0805` + `0805`/`1206` | `0805L075ULYR` | SMD Silergy `SY6280AAC` (`SOT-23-5`, `C55136`) |
| **1S Load-Share & Switch (Lite)** | `2× AO3401A` P-MOSFETs (`Q_LOAD` + `Q_SW`) + `SS-12D00` gate slide switch | `SOT-23-3` + THT `SS-12D00` | `C20917` / `C347476` | Same (`AO3401A` `C20917` + SMD/THT slide switch) |
| **7–30V Buck & Prot. (RX)** | `SMBJ30A` TVS + `DMP4025L` (`40V` P-FET + `12V` Zener) + `Matek Micro BEC 6-30V` (or `Pololu D24V22F5`) | `SMB` + `SOT-23` + `3-pad` (`10 × 14 mm` / `17.8 × 12.7 mm`) | `Matek Micro BEC 6-30V` / `Pololu #2858` | SMD TI `LMR51430` / `TPS54331` (`36V`+) buck + `SMBJ30A` |
| **Rail ORing & 3.3V LDO** | `SS24` (`5V` ORing) + Low-Dropout `3.3V` LDO (`XC6220B331MR-G` / `HT7833`) + Ideal Diode (`LM66100`) | `SMA` + `SOT-23-5`/`SOT-89` + `SC-70-6` | `C86534` / `C50936` / `C2869734` | Same SMD power-tree ICs |
| **CAN Bus & ESD (RX)** | `SN65HVD230DR` (`3.3 V`) + `PESD1CAN` + `120 Ω` `JP_TERM` | `SOIC-8` + `SOT-23-3` + `2p` `2.54 mm` jumper | `C12084` + `C38838` | Same (`C12084` + `C38838`) |
| **PWM / Serial / UI** | `BAT54`/`1N5819WS` (`DROID_RX` reverse-block), `0805` passives, `0805` LED (`GPIO2`), `6×6 mm` tact switches, unpopulated `2.54 mm` headers | `SOD-323` + `0805` + THT `6×6 mm` + THT `2.54 mm` | Standard JLCPCB `0805` | Same + `74HCT125` (`5 V` PWM buffer on RX) |

### 5. Mechanical PCB Dimensions, Antenna Keepouts, & `EasyEDA Pro` CAD Workflow

Both PCBs use standard **2-layer `1.6 mm` FR4 (`HASL` / `ENIG`) within JLCPCB's `<= 100 × 100 mm` `$2` promotional envelope** with `R = 3.0 mm` rounded corners and `4× M3` (`Ø 3.2 mm` drill, `Ø 6.2 mm` courtyard) corner mounting holes inset **`3.5 mm`** from board edges:

1. **`R2Mote Lite` Carrier Board (`90.0 × 60.0 mm`, `83.0 × 53.0 mm` `M3` hole grid — Double-Sided Functional Split)**:
   - **Top Side (`F.Cu` — Electronics Bay)**:
     - *Left Zone*: `38-pin` `ESP32` DevKit (`54.4 × 27.9 mm`) oriented vertically with its **USB port flush on the Bottom edge (`Y = 0`)**, `5.6 mm` top margin, and its **`ESP32-WROOM-32E` PCB antenna overhanging a copper-free `F.Cu`/`B.Cu` cutout near the Top-Left edge**.
     - *Bottom-Right Zone*: `4-pin` ELRS module (`22 × 14 mm` keepout + `JP_ELRS_BOOT`) with its `2.4 GHz` dipole T-antenna routed **orthogonally (`90°` cross-polarized) along the Right/Bottom-Right PETG enclosure wall**, achieving **`~60–65 mm` physical separation** (`> 35–40 mm` minimum) from the ESP32 Bluetooth antenna.
     - *Top-Right & Center Zone*: Unpopulated `HW-244` (`38 × 23 mm`) footprint with female **USB-A flush on the Top edge (`Y = 60 mm`)**; unpopulated **`4-pin I2C` + `8-pin SPI` display headers** centered beneath the top lid window; `PAIR`, `BIND / WIFI`, `SW_PWR`, `GPIO2` status LED, and `TP4056` charge-LED light-pipe window aligned along the accessible edge.
   - **Bottom Side (`B.Cu` — Isolated Snap-Hatch Battery Bay)**:
     - Centered vertically (`Y ≈ 19.5–40.5 mm`, completely clear of the `Y = 3.5 mm` and `Y = 56.5 mm` corner `M3` standoffs!) to fit **either** the `77.0 × 21.0 mm` through-hole `18650` holder **or** a right-angle `JST-PH 2-pin` (`S2B-PH-K-S`) `1S` LiPo pouch connector under a tool-free PETG snap hatch.

2. **`R2Mote RX` Carrier Board (`72.0 × 50.0 mm`, `65.0 × 43.0 mm` `M3` hole grid — Single-Sided Top Layout)**:
   - *Bottom/Front Harness Edge*: Groups `VIN (7–30 V)`, `5V_BEC`, `2× 4-pin CAN` daisy-chain headers flanked by **`4.0 × 1.8 mm` oval PCB zip-tie strain-relief slots**, `4-pin` Droid Serial, and `4× 3-pin PWM` (`CH1–CH4`).
   - *Left / Top-Left Edge*: `38-pin` `ESP32` DevKit positioned horizontally/flush with its USB port accessible at the edge for pit-table WebSerial diagnostics, adjacent to `BIND / WIFI` (`GPIO35`) and `LED_STATUS` (`GPIO2`).
   - *Top-Right RF Edge*: `4-pin` ELRS receiver (`22 × 14 mm` keepout) isolated away from the `Matek Micro BEC 6-30V` / `Pololu D24V22F5` buck module and CAN harness, with enclosure exit slots for single or dual Diversity coax pigtails.

3. **Target EDA Tool & Automated Starter Generation (`EasyEDA Pro` via Native `KiCad` Project Import)**:
   - Standardize PCB layout, LCSC part binding, DRC, and future Stage 2 JLCPCB PCBA assembly exports on **`EasyEDA Pro`**, bootstrapped from deterministic Python-built **KiCad starter `.zip` archives** (`r2mote-lite-carrier` and `r2mote-rx-carrier`: `.kicad_pro`, net-labeled `.kicad_sch` with `LCSC` `Cxxxxxx` fields, exact `90 × 60 mm` and `72 × 50 mm` `.kicad_pcb` outlines, `M3` holes, strain-relief cutouts, antenna keepouts, and placed footprints).

## Consequences

- **Positive**: Eliminates catastrophic `24 V` (`6S`) buck overvoltage (`Matek Micro BEC 6-30V` / `Pololu D24V22F5` vs `20 V`-max `MINI560`), fixes `TP4056` infinite-charging and `3.3 V` USB dropout via true AN1149 P-MOSFET load-sharing + `Pololu U3V40F5` + `XC6220`/`HT7833` LDO, prevents `WROVER` `GPIO16/17` dead-radio builds, gives clean `90 × 60 mm` mechanical clearance inside JLCPCB's `$2` tier, and routes all Tier 1 & Tier 2 interfaces on a single Stage 1 PCB spin.
- **Negative / Trade-offs**: Builders must verify `25.40 mm` (`1.0"`) row pitch when purchasing 38-pin USB-C `WROOM-32` DevKit clones and must populate only one battery connector (`18650` *or* polarity-checked `JST-PH`) on **R2Mote Lite**.
