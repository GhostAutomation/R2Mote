# R2Mote Stage 1 Carrier Boards, BOM & PETG Enclosures

This directory contains the complete, deterministic **KiCad 8.0 -> EasyEDA Pro** starter projects, verified **LCSC Bill of Materials (BOM)**, **PETG 3D-printable enclosures**, and **automated validation scripts** for the **R2Mote Tier 1 — C2B5 Convention MVP** ([ADR 0007](../docs/adr/0007-stage1-carrier-board-pinout-power-bom-and-pcb-layout.md)).

Both Stage 1 Carrier Boards fit well inside JLCPCB's **`<= 100 x 100 mm` `$2` 2-layer `1.6 mm` FR4 promotional tier** and expose **100% of Tier 1 and Tier 2 footprints** from Day 1 so zero PCB respin is needed for future firmware releases.

---

## 1. Directory Layout

| Path | Description |
| :--- | :--- |
| `r2mote-lite-carrier/` | KiCad 8.0 starter project (`90.0 x 60.0 mm`, `83.0 x 53.0 mm` `M3` grid) for the handheld/belt **R2Mote Lite** gamepad-to-ELRS bridge |
| `r2mote-rx-carrier/` | KiCad 8.0 starter project (`72.0 x 50.0 mm`, `65.0 x 43.0 mm` `M3` grid) for the droid-side **R2Mote RX** receiver & CAN/Serial/PWM hub |
| `bom/stage1-bom-lite.csv` | Complete **R2Mote Lite** Stage 1 BOM with verified `LCSC Cxxxxxx` numbers, module MPNs, and DNP options |
| `bom/stage1-bom-rx.csv` | Complete **R2Mote RX** Stage 1 BOM with verified `LCSC Cxxxxxx` numbers, module MPNs, and DNP options |
| `enclosures/scad/` | Parametric OpenSCAD models (`r2mote_lite_enclosure.scad`, `r2mote_rx_enclosure.scad`) |
| `enclosures/stl/` | Ready-to-slice watertight 2-manifold ASCII `.stl` meshes for **R2Mote Lite** (body, lid, rear snap battery hatch, removable belt clip) and **R2Mote RX** (flanged base, harness/display lid) |
| `scripts/` | Deterministic generators (`generate_kicad_projects.py`, `generate_enclosures.py`), `.zip` packager (`package_zips.py`), and comprehensive verifier (`validate_hardware.py`) |
| `ci/hardware-ci.yml` | Ready-to-enable GitHub Actions CI workflow (`kicad-cli sch erc`, `kicad-cli pcb drc --schematic-parity`, `openscad`, and `.zip` artifact uploads) |

---

## 2. Critical Hardware Rules & Sourcing Warnings (Read Before Ordering!)

1. **`4 MB ESP32-WROOM-32` ONLY — `ESP32-WROVER` / `-VE` Strictly Banned**:
   - Use a **`38-pin` (`25.40 mm` / `1.00"` row pitch) `ESP32-WROOM-32` (`4 MB` Flash, No PSRAM)** USB-C DevKitC V4 clone or genuine Micro-USB **`ESP32-DevKitC-32E`**.
   - **NEVER use `ESP32-WROVER` or `ESP32-DevKitC-VE`**: internal PSRAM occupies **`GPIO16` and `GPIO17`**, permanently breaking the `420,000` baud `UART1` ExpressLRS CRSF link.
   - Always measure the row-to-row pin spacing (`25.40 mm` / `1.00"`, **not** `22.86 mm` / `0.9"`) before soldering the two `1x19` female socket strips.
2. **ExpressLRS 2.4 GHz Module Selection**:
   - **R2Mote Lite (`Internal RX_AS_TX`)**: Strictly populate a true **`100 mW` PA-equipped** receiver flashed as TX — **`RadioMaster XR1` (2.4 GHz)** or **`RadioMaster RP3 V2`**. Do **NOT** use `10 mW` `RP1`/`RP2` modules as the convention transmitter.
   - **R2Mote RX**: Supports **`RadioMaster XR1`**, **`RP3 V2`** (`100 mW` Diversity with dual antenna coax exits), or **`RP1` / `RP2`** (`10 mW`).
3. **R2Mote Lite Single-Battery Rule & Polarity Check**:
   - The isolated rear battery bay (`B.Cu`) includes footprints for **both** a `18650` holder (`Keystone 1043`/`1042` / `BH-18650-1P`) **and** a right-angle `JST-PH 2-pin` (`S2B-PH-K-S`, `LCSC C173752`) `1S` LiPo connector.
   - **POPULATE ONLY ONE BATTERY CONNECTOR PER BOARD** (never both simultaneously).
   - **Verify `JST-PH` LiPo wire polarity with a multimeter** before plugging in any pouch cell (commercial `JST-PH` leads exist in both polarities!).
   - If populating the optional Tier 2 **`HW-244` (`MAX3421E`)** Mini USB Host Shield, **cut its factory `3.3 V VBUS` solder jumper trace** and bridge its `VBUS` pad to `RAW` (`Pin 24`) so connected gamepads receive `750 mA` `PPTC`-protected `+5.0 V` from **`Pololu U3V40F5`**.
4. **Regulator Mandates (`NO AMS1117-3.3` & `NO MINI560`)**:
   - **Both Boards (`3.3 V` LDO)**: Populate a true low-dropout CMOS `3.3 V` regulator (**`XC6220B331MR-G` `SOT-23-5` `LCSC C86534`**, or alternate `HT7833` `SOT-89` `LCSC C50936`) feeding **`LM66100DCKR` (`SC-70-6` `LCSC C2869734`)**. High-dropout `AMS1117-3.3` (`>= 1.1 V` drop) browns out on USB bypass (`~4.35 V`) and is **strictly banned**.
   - **R2Mote Lite (`5 V` Boost)**: Populate **`Pololu U3V40F5`** (`1.3–5.5 V` input rated, fixed `5.0 V / 2.0 A`).
   - **R2Mote RX (`7–30 V` -> `5 V` Buck)**: Populate **`Matek Micro BEC 6-30V`** (default `5.0 V` output without bridging `12 V` jumper) or **`Pololu D24V22F5` (`#2858`, `5.3–36 V` in)**. **`20 V`-max `MINI560` (`JW5068A`) buck modules blow up on `24 V` / `6S` (`25.2–29.2 V`) droid batteries and are strictly banned.**

---

## 3. Unified `pins_common.h` GPIO Allocation

All silicon-trap pins (`EN`, `GPIO0`, `GPIO1`, `GPIO3`, `GPIO6–11`, `GPIO12`) are left strictly unconnected (`no_connect`) on both Carrier Boards:

| ESP32 Pin | DevKitC V4 Pad | Lite Function | RX Function | Conditioning |
| :--- | :--- | :--- | :--- | :--- |
| `GPIO2` | `Pin 24 (J3-15)` | `LED_STATUS` | `LED_STATUS` | `2.2 kΩ` (`0805`) -> Green `0805` LED -> `GND` |
| `GPIO4` | `Pin 26 (J3-13)` | `MAX_CS` (`HW-244`) | `CAN_TX` (`SN65HVD230 D`) | `10 kΩ` pull-up to `3V3_CARRIER` |
| `GPIO5` | `Pin 29 (J3-10)` | `DISP_CS` (`SPI`) | `DISP_CS` (`SPI`) | `10 kΩ` pull-up to `3V3_CARRIER` |
| `GPIO13` | `Pin 15 (J2-15)` | `TP1` (`SPARE_IO13`) | `PWM_CH3` | RX: `10 kΩ` pull-down + `220 Ω` series |
| `GPIO14` | `Pin 12 (J2-12)` | `TP2` (`SPARE_IO14`) | `PWM_CH4` | RX: `10 kΩ` pull-down + `220 Ω` series |
| `GPIO15` | `Pin 23 (J3-16)` | `DISP_BLK` (`SPI`) | `DISP_BLK` (`SPI`) | Direct (`MTDO` — **zero** pull-down) |
| `GPIO16` | `Pin 27 (J3-12)` | `ELRS_RX` (`<- TX`) | `ELRS_RX` (`<- TX`) | `420k` `UART1 RX` (`3.3 V` CRSF) |
| `GPIO17` | `Pin 28 (J3-11)` | `ELRS_TX` (`-> RX`) | `ELRS_TX` (`-> RX`) | `420k` `UART1 TX` + Lite `JP_ELRS_BOOT` (DNP) |
| `GPIO18` | `Pin 30 (J3-9)` | `SPI_SCK` | `SPI_SCK` | Shared `VSPI SCK` (`8p TFT` + Lite `HW-244`) |
| `GPIO19` | `Pin 31 (J3-8)` | `SPI_MISO` (`HW-244`) | `NC` | Lite `VSPI MISO` |
| `GPIO21` | `Pin 33 (J3-6)` | `I2C_SDA` | `I2C_SDA` | `4.7 kΩ` pull-up to `3V3_CARRIER` |
| `GPIO22` | `Pin 36 (J3-3)` | `I2C_SCL` | `I2C_SCL` | `4.7 kΩ` pull-up to `3V3_CARRIER` |
| `GPIO23` | `Pin 37 (J3-2)` | `SPI_MOSI` | `SPI_MOSI` | Shared `VSPI MOSI` (`8p TFT` + Lite `HW-244`) |
| `GPIO25` | `Pin 9 (J2-9)` | `TP3` (`SPARE_IO25`) | `PWM_CH1` | RX: `10 kΩ` pull-down + `220 Ω` series |
| `GPIO26` | `Pin 10 (J2-10)` | `TP4` (`SPARE_IO26`) | `PWM_CH2` | RX: `10 kΩ` pull-down + `220 Ω` series |
| `GPIO27` | `Pin 11 (J2-11)` | `DISP_DC` (`SPI`) | `DISP_DC` (`SPI`) | `8-pin SPI` Display Data/Command |
| `GPIO32` | `Pin 7 (J2-7)` | `MAX_RST` (`HW-244`) | `DROID_TX` (`UART2`) | RX: `220 Ω` series (supports `UART_SIGNAL_TXD_INV`) |
| `GPIO33` | `Pin 8 (J2-8)` | `DISP_RES` (`SPI`) | `DISP_RES` (`SPI`) | `8-pin SPI` Display Reset |
| `GPIO34` | `Pin 5 (J2-5)` | `ADC_PWR` (`2:1`) | `ADC_PWR` (`11:1`) | `ADC1_CH6`: `100 nF` filter (+ `3.3 V` Zener on RX) |
| `GPIO35` | `Pin 6 (J2-6)` | `BTN_BIND_WIFI` | `BTN_BIND_WIFI` | `6x6 mm` tact + external `10 kΩ` pull-up + `100 nF` |
| `GPIO36` | `Pin 3 (J2-3)` | `BTN_PAIR` | `CAN_RX` (`SN65HVD230 R`) | External `10 kΩ` pull-up (+ `100 nF` on Lite) |
| `GPIO39` | `Pin 4 (J2-4)` | `MAX_INT` (`HW-244`) | `DROID_RX` (`UART2`) | External `10 kΩ` pull-up; RX via `1N5819WS` Anode (`K` = ext pin) |

---

## 4. EasyEDA Pro One-Click Import & Routing Guide

1. **Generate Import-Ready `.zip` Archives**:
   ```bash
   python3 hardware/scripts/package_zips.py
   ```
   This produces `hardware/dist/r2mote-lite-carrier-kicad.zip` and `hardware/dist/r2mote-rx-carrier-kicad.zip`.
2. **Import into EasyEDA Pro**:
   - Open **EasyEDA Pro** (`pro.easyeda.com` or desktop client).
   - Click **`File -> Import -> KiCad...`** and select `r2mote-lite-carrier-kicad.zip` (or `r2mote-rx-carrier-kicad.zip`).
   - Confirm importing both the schematic, PCB layout, custom `r2mote.pretty` footprints, mechanical `Edge.Cuts` rounded outlines/slots, and antenna `Keepout` regions.
3. **Bind LCSC Numbers & Route Copper**:
   - Open **`Tools -> Component Attributes`** to inspect pre-populated `LCSC` (`Cxxxxxx`) and `MPN` fields matching `bom/stage1-bom-*.csv`.
   - Route power rails (`BAT_P`, `BAT_N`, `TP_OUT_P`, `V_MUX`, `VIN_BOOST`, `+5V_BOOST`, `VIN`, `VIN_PROT`, `+5V_BUCK`, `+5V_SYS`, `3V3_CARRIER`, `V_PWM`) at **`0.6–1.0 mm`** (`24–40 mil`) trace width.
   - Route `CAN_H` / `CAN_L` on **R2Mote RX** as a parallel adjacent pair (`0.3 mm` width, `0.25 mm` spacing) directly through `D7` (`PESD1CAN`) and `JP1`/`R7` (`120 Ω`) between `J6` and `J7`.
   - Pour **`GND` copper zones** on `F.Cu` and `B.Cu` (`0.3 mm` clearance); EasyEDA Pro automatically respects the embedded `ESP32_ANTENNA_KEEPOUT` and `ELRS_ANTENNA_KEEPOUT` copper-free zones.
   - Run **`Design -> Check DRC`**, verify **0 errors**, and export Gerbers for JLCPCB (`2 Layers`, `1.6 mm` FR4, `1 oz` copper, `HASL` or `ENIG`).

---

## 5. PETG Enclosure 3D Printing Guide (`enclosures/`)

- **Material**: **PETG** (recommended over PLA for convention heat resistance inside droids and car trunks, and required for compliant living-flex snap latches on the Lite battery hatch and belt clip). Do **not** use carbon-fiber-filled filaments (RF attenuation at 2.4 GHz).
- **Slicer Settings**: `0.4 mm` nozzle, `0.20 mm` layer height, **`3–4` wall perimeters**, `4` top/bottom solid layers, `25–30%` gyroid infill, **no supports required**:
  - `r2mote-lite-body.stl`: Print rear-face (`Z = 0`) flat on build plate; the `HW-244` USB-A port includes a `0.4 mm` single-wall sacrificial skin that stays sealed for wireless Tier 1 builds and snips open cleanly with flush cutters for Tier 2 USB Host builds.
  - `r2mote-lite-lid.stl` & `r2mote-rx-lid.stl`: Print outer top face flat on build plate (`180°` flip in slicer).
  - `r2mote-lite-battery-hatch.stl`: Print flat; snaps tool-free into the rear `80 x 38 mm` bay clearing both `18650` and `JST-PH` cells.
  - `r2mote-lite-belt-clip.stl`: Print on its side (`X` face down) so layer lines run continuously around the spring loop for maximum strength.
  - `r2mote-rx-base.stl`: Print bottom flat on build plate; secure inside the droid with `2x M4` bolts through the side ears and route zip-ties through the PCB's `4.0 x 1.8 mm` CAN strain-relief slots.

---

## 6. Pre-Power-On Multimeter Checklist

Perform all checks **before** inserting the socketed `ESP32-WROOM-32` DevKit or soldering/plugging the `ExpressLRS` module:

1. **Zero Short-Circuit Check (Unpowered, Resistance Mode)**:
   - Verify `> 10 kΩ` between `GND` and each rail: `EXT_5V`, `+5V_SYS`, `3V3_CARRIER`, `3V3_DEVKIT`, plus `V_MUX` / `+5V_BOOST` (Lite) or `VIN` / `VIN_PROT` / `+5V_BUCK` / `V_PWM` (RX).
   - **RX Isolation Check**: Confirm infinite resistance (`OL`) between `V_PWM` (center pin of `J9–J12`) and `+5V_SYS` / `3V3_CARRIER` / `GND`.
   - **RX Droid Serial Diode Check**: In diode-test mode, verify `D8` (`1N5819WS`) blocks from external `J8 Pin 4 (DROID_RX)` (`+` red probe) to `U1 Pin 4 (GPIO39)` (`-` black probe -> `OL`), and conducts (`~0.22–0.32 V`) with probes reversed.
2. **Regulator & Load-Sharing Bring-Up**:
   - **Lite**: Confirm **only ONE** battery connector (`BT1` `18650` *or* polarity-verified `J4` `JST-PH`) is populated. Insert a `3.7 V` `1S` cell with `SW1 = OFF` (`+5V_SYS = 0 V`), switch `SW1 = ON`, and verify `+5V_BOOST = 5.00 V ± 0.15 V` (`Pololu U3V40F5`), `+5V_SYS ≈ 4.70 V`, and `3V3_CARRIER = 3.30 V ± 0.05 V` (`XC6220B331MR-G`). Plug `5 V` into `EXT_5V` and verify `Q1` (`AO3401A`) gate rises to `EXT_5V`, isolating `TP4056 OUT+` from system load.
   - **RX**: Apply `12 V` (and if running a `24 V` / `6S` droid, test at `25.2–28.0 V`) to `J4` (`VIN`). Verify `VIN_PROT` tracks `VIN`, `+5V_BUCK = 5.00 V ± 0.15 V` (`Matek Micro BEC 6-30V` — confirm `12 V` solder jumper on BEC is **OPEN**!), `3V3_CARRIER = 3.30 V ± 0.05 V`, and `ADC_PWR` (`U1 Pin 5`) reads `VIN / 11` (`~1.09 V` at `12.0 V`, `~2.18 V` at `24.0 V`, clamped `<= 3.3 V`).
3. **Final Module Installation**:
   - Power down completely, confirm `U1` is a **`4 MB ESP32-WROOM-32`** (`NO WROVER`), seat `U1` with its **USB port aligned to the PCB `"USB"` silkscreen marker**, and connect the `2.4 GHz` antenna to the ExpressLRS module **before** applying power.

---

## 7. Local Validation & Enabling GitHub Actions CI

Run the deterministic generation and verification suite locally at any time:

```bash
python3 hardware/scripts/generate_kicad_projects.py
python3 hardware/scripts/generate_enclosures.py
python3 hardware/scripts/validate_hardware.py
python3 hardware/scripts/package_zips.py
```

To enable automated cloud `kicad-cli` ERC/DRC + `openscad` rendering on every push/PR, copy the ready-to-use workflow file into `.github/workflows/` using an account with `workflows: write` permission:

```bash
mkdir -p .github/workflows
cp hardware/ci/hardware-ci.yml .github/workflows/hardware-ci.yml
```
