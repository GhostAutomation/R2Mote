#!/usr/bin/env python3
"""Deterministic generator for R2Mote Stage 1 Carrier Board KiCad 8 projects & BOM CSVs."""

from __future__ import annotations

import csv
import math
import sys
from collections import OrderedDict
from pathlib import Path
from typing import Dict, List, Optional

SCRIPT_DIR = Path(__file__).resolve().parent
if str(SCRIPT_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPT_DIR))

from kicad_board_builder import (
    BoardDesign,
    BoardText,
    ComponentInstance,
    KeepoutZone,
    OvalSlot,
    write_board_project,
)
from kicad_library import (
    add_oriented_footprints_and_symbols,
    build_footprint_specs,
    build_symbol_specs,
)

REPO_ROOT = SCRIPT_DIR.parent.parent
HARDWARE_DIR = REPO_ROOT / "hardware"


def _esp32_base_pins(overrides: Dict[str, Optional[str]]) -> Dict[str, Optional[str]]:
    """Build full 38-pin dictionary with silicon-trap pins explicitly None (no_connect)."""
    pins: Dict[str, Optional[str]] = {str(i): None for i in range(1, 39)}
    # Shared power & ground
    pins["1"] = "3V3_DEVKIT"
    pins["14"] = "GND"
    pins["19"] = "EXT_5V"
    pins["32"] = "GND"
    pins["38"] = "GND"
    # Shared signals across Lite and RX (pins_common.h)
    pins["5"] = "ADC_PWR"         # GPIO34
    pins["6"] = "BTN_BIND_WIFI"   # GPIO35
    pins["8"] = "DISP_RES"        # GPIO33
    pins["11"] = "DISP_DC"        # GPIO27
    pins["23"] = "DISP_BLK"       # GPIO15 (NO pull-down)
    pins["24"] = "LED_STATUS_MCU" # GPIO2
    pins["27"] = "ELRS_RX"        # GPIO16 <- ELRS TX
    pins["28"] = "ELRS_TX"        # GPIO17 -> ELRS RX
    pins["29"] = "DISP_CS"        # GPIO5
    pins["30"] = "SPI_SCK"        # GPIO18
    pins["33"] = "I2C_SDA"        # GPIO21
    pins["36"] = "I2C_SCL"        # GPIO22
    pins["37"] = "SPI_MOSI"       # GPIO23
    pins.update(overrides)
    return pins


def build_lite_board() -> BoardDesign:
    """Define R2Mote Lite Stage 1 Carrier Board (90.0 x 60.0 mm, R=3.0 mm)."""
    esp_pins = _esp32_base_pins(
        {
            "3": "BTN_PAIR",      # GPIO36 (VP)
            "4": "MAX_INT",       # GPIO39 (VN)
            "7": "MAX_RST",       # GPIO32
            "9": "SPARE_IO25",    # GPIO25
            "10": "SPARE_IO26",   # GPIO26
            "12": "SPARE_IO14",   # GPIO14
            "15": "SPARE_IO13",   # GPIO13
            "26": "MAX_CS",       # GPIO4
            "31": "SPI_MISO",     # GPIO19
        }
    )

    hw_pins: Dict[str, Optional[str]] = {str(i): None for i in range(1, 25)}
    hw_pins.update(
        {
            "3": "MAX_RST",
            "4": "GND",
            "12": "MAX_INT",
            "13": "MAX_CS",
            "14": "SPI_MOSI",
            "15": "SPI_MISO",
            "16": "SPI_SCK",
            "21": "3V3_CARRIER",
            "22": "MAX_RST",
            "23": "GND",
            "24": "VBUS_USB_A",
        }
    )

    comps: List[ComponentInstance] = [
        # Mounting Holes (83.0 x 53.0 mm grid, 3.5 mm inset on 90.0 x 60.0 mm PCB)
        ComponentInstance("H1", "MountingHole", "M3_Hole", "NONE", "M3_NPTH", {}, (480.0, 40.0), (103.5, 103.5)),
        ComponentInstance("H2", "MountingHole", "M3_Hole", "NONE", "M3_NPTH", {}, (480.0, 60.0), (186.5, 103.5)),
        ComponentInstance("H3", "MountingHole", "M3_Hole", "NONE", "M3_NPTH", {}, (480.0, 80.0), (103.5, 156.5)),
        ComponentInstance("H4", "MountingHole", "M3_Hole", "NONE", "M3_NPTH", {}, (480.0, 100.0), (186.5, 156.5)),

        # Host MCU Socket (Top-Left antenna, Bottom-flush USB)
        ComponentInstance(
            "U1",
            "ESP32_DevKitC_38",
            "ESP32-WROOM-32_38Pin_4MB",
            "MODULE",
            "ESP32-DevKitC-32E (4MB WROOM-32, NO WROVER)",
            esp_pins,
            (80.0, 50.0),
            (121.0, 134.72),
            notes="2x 1x19 2.54mm female sockets (25.40mm row spacing); 4MB WROOM-32 ONLY — NO WROVER",
        ),

        # Optional HW-244 MAX3421E USB-A Host (Top-Right, USB-A at Top edge, DNP in Tier 1)
        ComponentInstance(
            "U2",
            "HW244_MAX3421E",
            "HW-244_MAX3421E_DNP",
            "MODULE",
            "HW-244 Mini USB Host Shield 2.0",
            hw_pins,
            (190.0, 50.0),
            (172.0, 116.5),
            dnp=True,
            notes="Optional Tier 2 plug-in module; cut factory 3.3V VBUS jumper and bridge VBUS to RAW",
        ),

        # Orthogonal Bottom-Right ELRS Module (>= 60mm separation from ESP32 antenna)
        ComponentInstance(
            "J1",
            "ELRS_Module_1x04",
            "ELRS_2G4_100mW",
            "MODULE",
            "RadioMaster XR1 / RP3 V2 (100mW 2.4GHz)",
            {"1": "GND", "2": "+5V_SYS", "3": "ELRS_RX", "4": "ELRS_TX"},
            (190.0, 140.0),
            (171.5, 152.2),
            notes="100mW PA required for Internal RX_AS_TX (RadioMaster XR1 or RP3 V2 only; NO RP1/RP2)",
        ),
        ComponentInstance(
            "JP1",
            "Conn_01x02",
            "JP_ELRS_BOOT_DNP",
            "C124375",
            "PinHeader_1x02_P2.54mm",
            {"1": "ELRS_TX", "2": "GND"},
            (190.0, 175.0),
            (157.6, 157.5),
            dnp=True,
            notes="Unpopulated 2-pad wired bootloader recovery jumper near ELRS header",
        ),

        # Shared Unpopulated Display Headers (Center Top)
        ComponentInstance(
            "J2",
            "Conn_01x04",
            "DISP_I2C_4P_DNP",
            "C124378",
            "PinHeader_1x04_P2.54mm",
            {"1": "GND", "2": "3V3_CARRIER", "3": "I2C_SCL", "4": "I2C_SDA"},
            (190.0, 205.0),
            (148.0, 102.5),
            dnp=True,
            notes="Shared 4-pin I2C OLED header (1:GND 2:3V3 3:SCL 4:SDA)",
        ),
        ComponentInstance(
            "J3",
            "Conn_01x08",
            "DISP_SPI_8P_DNP",
            "C124382",
            "PinHeader_1x08_P2.54mm",
            {
                "1": "GND",
                "2": "3V3_CARRIER",
                "3": "SPI_SCK",
                "4": "SPI_MOSI",
                "5": "DISP_RES",
                "6": "DISP_DC",
                "7": "DISP_CS",
                "8": "DISP_BLK",
            },
            (190.0, 235.0),
            (148.0, 106.0),
            dnp=True,
            notes="Shared 8-pin SPI IPS TFT header (1:GND 2:3V3 3:SCK 4:MOSI 5:RES 6:DC 7:CS 8:BLK)",
        ),

        # Isolated Rear Battery Bay on B.Cu (POPULATE ONE ONLY)
        ComponentInstance(
            "BT1",
            "BH_18650_1P",
            "18650_Holder_1S",
            "C49118395",
            "BH-18650-1P / Keystone 1043 / 1042",
            {"1": "BAT_P", "2": "BAT_N"},
            (300.0, 45.0),
            (148.0, 130.0),
            layer="B.Cu",
            notes="Rear battery bay Option A (18650 cell); POPULATE ONE BATTERY CONNECTOR ONLY",
        ),
        ComponentInstance(
            "J4",
            "JST_PH_2_RA",
            "JST_PH_2P_LiPo_OPT",
            "C173752",
            "S2B-PH-K-S(LF)(SN)",
            {"1": "BAT_P", "2": "BAT_N"},
            (300.0, 70.0),
            (121.0, 145.0),
            layer="B.Cu",
            dnp=True,
            notes="Rear battery bay Option B (1S LiPo pouch); POPULATE ONE ONLY & VERIFY POLARITY",
        ),

        # True AN1149 Load-Sharing Power Stage + Pololu U3V40F5 + XC6220 + LM66100
        ComponentInstance(
            "U3",
            "TP4056_03962A",
            "TP4056_DW01A_03962A",
            "MODULE",
            "TP4056 1A LiPo Charger w/ DW01A (03962A)",
            {
                "1": "EXT_5V",
                "2": "GND",
                "3": "BAT_P",
                "4": "BAT_N",
                "5": "TP_OUT_P",
                "6": "GND",
            },
            (300.0, 105.0),
            (145.0, 129.0),
            notes="1S charger + DW01A protection module; onboard USB port left unused",
        ),
        ComponentInstance(
            "Q1",
            "PMOS_SOT23",
            "AO3401A_LOAD",
            "C20917",
            "AO3401A",
            {"1": "EXT_5V", "2": "V_MUX", "3": "TP_OUT_P"},
            (300.0, 145.0),
            (157.5, 120.0),
            notes="AN1149 load-sharing P-MOSFET (Drain=TP4056 OUT+, Source=V_MUX, Gate=EXT_5V)",
        ),
        ComponentInstance(
            "D1",
            "D_Schottky_SMA",
            "SS24_USB_PRE",
            "C7420362",
            "SS24",
            {"2": "EXT_5V", "1": "V_MUX"},
            (300.0, 170.0),
            (158.0, 125.0),
            notes="AN1149 USB pre-ORing Schottky isolating battery/TP4056 when USB is plugged in",
        ),
        ComponentInstance(
            "R7",
            "R_0805",
            "100k",
            "C17407",
            "0805W8F1003T5E",
            {"1": "EXT_5V", "2": "GND"},
            (300.0, 195.0),
            (157.5, 115.5),
            notes="EXT_5V gate pull-down resistor for Q_LOAD",
        ),
        ComponentInstance(
            "Q2",
            "PMOS_SOT23",
            "AO3401A_SW",
            "C20917",
            "AO3401A",
            {"1": "SW_PWR_GATE", "2": "V_MUX", "3": "VIN_BOOST"},
            (300.0, 220.0),
            (157.5, 130.0),
            notes="High-side zero-wear power switch P-MOSFET feeding Pololu U3V40F5",
        ),
        ComponentInstance(
            "R8",
            "R_0805",
            "100k",
            "C17407",
            "0805W8F1003T5E",
            {"1": "V_MUX", "2": "SW_PWR_GATE"},
            (300.0, 245.0),
            (157.5, 134.2),
            notes="Gate-source pull-up resistor for Q_SW",
        ),
        ComponentInstance(
            "SW1",
            "SW_Slide_SS12D00",
            "SS-12D00_PWR",
            "C347476",
            "SS-12D00G3",
            {"1": "GND", "2": "SW_PWR_GATE", "3": None},
            (300.0, 270.0),
            (140.5, 156.5),
            notes="Slide switch pulling Q_SW gate to GND",
        ),
        ComponentInstance(
            "U4",
            "Pololu_U3V40F5",
            "Pololu_U3V40F5",
            "MODULE",
            "Pololu U3V40F5 (#2891 / #4012)",
            {"1": "VIN_BOOST", "2": "GND", "3": "+5V_BOOST"},
            (300.0, 300.0),
            (170.5, 139.0),
            notes="1.3-5.5V input synchronous 5.0V / 2.0A boost regulator",
        ),
        ComponentInstance(
            "C5",
            "C_0805",
            "10uF",
            "C15850",
            "CL21A106KAYNNNE",
            {"1": "VIN_BOOST", "2": "GND"},
            (300.0, 330.0),
            (157.5, 138.0),
            notes="Boost input decoupling capacitor",
        ),
        ComponentInstance(
            "F1",
            "Fuse_PPTC_0805",
            "750mA_PPTC",
            "C7472573",
            "0805L075ULYR / 0805L075/16AR",
            {"1": "+5V_BOOST", "2": "VBUS_USB_A"},
            (300.0, 355.0),
            (184.5, 114.0),
            notes="750mA resettable PPTC fuse protecting HW-244 USB-A VBUS",
        ),
        ComponentInstance(
            "C1",
            "C_1206",
            "100uF",
            "C15008",
            "CL31A107MQHNNNE",
            {"1": "VBUS_USB_A", "2": "GND"},
            (300.0, 380.0),
            (184.5, 118.0),
            notes="Bulk VBUS decoupling capacitor for USB-A gamepad hot-plug",
        ),
        ComponentInstance(
            "D2",
            "D_Schottky_SMA",
            "SS24_BOOST",
            "C7420362",
            "SS24",
            {"2": "+5V_BOOST", "1": "+5V_SYS"},
            (400.0, 45.0),
            (184.5, 136.0),
            notes="5V boost rail ORing Schottky onto +5V_SYS",
        ),
        ComponentInstance(
            "D3",
            "D_Schottky_SMA",
            "SS24_USB_BYP",
            "C7420362",
            "SS24",
            {"2": "EXT_5V", "1": "+5V_SYS"},
            (400.0, 70.0),
            (184.5, 140.5),
            notes="SW_PWR=OFF USB flashing/WebSerial bypass Schottky onto +5V_SYS",
        ),
        ComponentInstance(
            "U5",
            "XC6220B331MR",
            "XC6220B331MR-G",
            "C86534",
            "XC6220B331MR-G",
            {"1": "+5V_SYS", "3": "+5V_SYS", "2": "GND", "5": "3V3_CARRIER", "4": None},
            (400.0, 100.0),
            (142.0, 144.0),
            notes="Mandatory low-dropout 3.3V 1A CMOS LDO (AMS1117-3.3 strictly banned; alt HT7833 C50936)",
        ),
        ComponentInstance(
            "C6",
            "C_0805",
            "10uF",
            "C15850",
            "CL21A106KAYNNNE",
            {"1": "+5V_SYS", "2": "GND"},
            (400.0, 130.0),
            (138.0, 144.0),
            notes="LDO input capacitor",
        ),
        ComponentInstance(
            "C7",
            "C_0805",
            "10uF",
            "C15850",
            "CL21A106KAYNNNE",
            {"1": "3V3_CARRIER", "2": "GND"},
            (400.0, 155.0),
            (146.2, 144.0),
            notes="LDO output capacitor",
        ),
        ComponentInstance(
            "U6",
            "LM66100DCKR",
            "LM66100DCKR",
            "C2869734",
            "LM66100DCKR",
            {"1": "3V3_CARRIER", "3": "3V3_DEVKIT", "2": "GND", "6": "3V3_DEVKIT", "5": None, "4": None},
            (400.0, 185.0),
            (150.5, 144.0),
            notes="Ideal diode isolating 3V3_CARRIER from DevKit 3V3 regulator during USB connection",
        ),
        ComponentInstance(
            "C8",
            "C_0805",
            "100nF",
            "C1711",
            "CL21B104KBCNNNC",
            {"1": "3V3_CARRIER", "2": "GND"},
            (400.0, 215.0),
            (154.5, 144.0),
            notes="Ideal diode input bypass capacitor",
        ),

        # Pull-ups, ADC Divider, LED, Buttons, and Spare Test Pads
        ComponentInstance(
            "R1",
            "R_0805",
            "4.7k",
            "C17673",
            "0805W8F4701T5E",
            {"1": "I2C_SCL", "2": "3V3_CARRIER"},
            (400.0, 240.0),
            (138.5, 110.0),
            notes="I2C SCL pull-up",
        ),
        ComponentInstance(
            "R2",
            "R_0805",
            "4.7k",
            "C17673",
            "0805W8F4701T5E",
            {"1": "I2C_SDA", "2": "3V3_CARRIER"},
            (400.0, 265.0),
            (143.0, 110.0),
            notes="I2C SDA pull-up",
        ),
        ComponentInstance(
            "R3",
            "R_0805",
            "10k",
            "C17414",
            "0805W8F1002T5E",
            {"1": "DISP_CS", "2": "3V3_CARRIER"},
            (400.0, 290.0),
            (147.5, 110.0),
            notes="SPI display CS pull-up (satisfies GPIO5 boot strapping)",
        ),
        ComponentInstance(
            "R4",
            "R_0805",
            "10k",
            "C17414",
            "0805W8F1002T5E",
            {"1": "MAX_CS", "2": "3V3_CARRIER"},
            (400.0, 315.0),
            (152.0, 110.0),
            notes="MAX3421E CS pull-up",
        ),
        ComponentInstance(
            "R5",
            "R_0805",
            "10k",
            "C17414",
            "0805W8F1002T5E",
            {"1": "MAX_INT", "2": "3V3_CARRIER"},
            (400.0, 340.0),
            (156.5, 110.0),
            notes="MAX3421E INT external pull-up (GPIO39 input-only)",
        ),
        ComponentInstance(
            "R6",
            "R_0805",
            "2.2k",
            "C17520",
            "0805W8F2201T5E",
            {"1": "LED_STATUS_MCU", "2": "LED_STATUS_A"},
            (480.0, 130.0),
            (138.0, 148.5),
            notes="GPIO2 status LED current-limiting resistor",
        ),
        ComponentInstance(
            "D4",
            "LED_0805",
            "LED_GREEN",
            "C2297",
            "KT-0805G",
            {"2": "LED_STATUS_A", "1": "GND"},
            (480.0, 155.0),
            (138.0, 151.5),
            notes="Active-high status LED on GPIO2",
        ),
        ComponentInstance(
            "R9",
            "R_0805",
            "100k",
            "C17407",
            "0805W8F1003T5E",
            {"1": "VIN_BOOST", "2": "ADC_PWR"},
            (480.0, 180.0),
            (138.5, 113.2),
            notes="1S battery ADC upper divider resistor (2:1)",
        ),
        ComponentInstance(
            "R10",
            "R_0805",
            "100k",
            "C17407",
            "0805W8F1003T5E",
            {"1": "ADC_PWR", "2": "GND"},
            (480.0, 205.0),
            (143.0, 113.2),
            notes="1S battery ADC lower divider resistor (2:1)",
        ),
        ComponentInstance(
            "C2",
            "C_0805",
            "100nF",
            "C1711",
            "CL21B104KBCNNNC",
            {"1": "ADC_PWR", "2": "GND"},
            (480.0, 230.0),
            (147.5, 113.2),
            notes="ADC_PWR RC filter capacitor (GPIO34)",
        ),
        ComponentInstance(
            "SW2",
            "SW_Tact_6x6mm",
            "BTN_PAIR",
            "C111374",
            "TS-1102-4316",
            {"1": "BTN_PAIR", "2": "GND"},
            (480.0, 260.0),
            (150.0, 156.2),
            notes="PAIR button (GPIO36: 3s hold Convention Lock pairing)",
        ),
        ComponentInstance(
            "R12",
            "R_0805",
            "10k",
            "C17414",
            "0805W8F1002T5E",
            {"1": "BTN_PAIR", "2": "3V3_CARRIER"},
            (480.0, 285.0),
            (143.5, 148.5),
            notes="External 10k pull-up for input-only GPIO36",
        ),
        ComponentInstance(
            "C4",
            "C_0805",
            "100nF",
            "C1711",
            "CL21B104KBCNNNC",
            {"1": "BTN_PAIR", "2": "GND"},
            (480.0, 310.0),
            (143.5, 151.0),
            notes="Hardware RC debounce capacitor for BTN_PAIR",
        ),
        ComponentInstance(
            "SW3",
            "SW_Tact_6x6mm",
            "BTN_BIND_WIFI",
            "C111374",
            "TS-1102-4316",
            {"1": "BTN_BIND_WIFI", "2": "GND"},
            (480.0, 335.0),
            (154.5, 149.3),
            notes="BIND / WIFI button (GPIO35: short press bind, 5s hold Maintenance Wi-Fi)",
        ),
        ComponentInstance(
            "R11",
            "R_0805",
            "10k",
            "C17414",
            "0805W8F1002T5E",
            {"1": "BTN_BIND_WIFI", "2": "3V3_CARRIER"},
            (480.0, 360.0),
            (152.0, 113.2),
            notes="External 10k pull-up for input-only GPIO35",
        ),
        ComponentInstance(
            "C3",
            "C_0805",
            "100nF",
            "C1711",
            "CL21B104KBCNNNC",
            {"1": "BTN_BIND_WIFI", "2": "GND"},
            (480.0, 385.0),
            (156.5, 113.2),
            notes="Hardware RC debounce capacitor for BTN_BIND_WIFI",
        ),
        ComponentInstance("TP1", "TestPoint", "TP_IO13", "NONE", "TP_1.5mm", {"1": "SPARE_IO13"}, (190.0, 290.0), (184.5, 122.5)),
        ComponentInstance("TP2", "TestPoint", "TP_IO14", "NONE", "TP_1.5mm", {"1": "SPARE_IO14"}, (190.0, 310.0), (184.5, 125.2)),
        ComponentInstance("TP3", "TestPoint", "TP_IO25", "NONE", "TP_1.5mm", {"1": "SPARE_IO25"}, (190.0, 330.0), (184.5, 127.9)),
        ComponentInstance("TP4", "TestPoint", "TP_IO26", "NONE", "TP_1.5mm", {"1": "SPARE_IO26"}, (190.0, 350.0), (184.5, 130.6)),
    ]

    keepouts = [
        KeepoutZone("ESP32_ANTENNA_KEEPOUT", 110.0, 100.0, 132.0, 110.5, ("F.Cu", "B.Cu")),
        KeepoutZone("ELRS_ANTENNA_KEEPOUT", 177.5, 145.4, 183.0, 159.0, ("F.Cu", "B.Cu")),
    ]

    texts = [
        BoardText("R2MOTE LITE CARRIER v1.0 (90x60mm)", 148.0, 100.9, "F.SilkS", 0.9, 0.16),
        BoardText("4MB WROOM-32 ONLY - NO WROVER / NO PSRAM (GPIO16/17)", 145.0, 159.1, "F.SilkS", 0.8, 0.15),
        BoardText("NO AMS1117-3.3 - USE XC6220 / HT7833 LDO", 145.0, 142.3, "F.SilkS", 0.75, 0.14),
        BoardText("POPULATE ONE ONLY - CHECK JST-PH POLARITY", 148.0, 117.0, "B.SilkS", 1.0, 0.18),
        BoardText("REAR SNAP BATTERY BAY: 18650 OR 1S JST-PH LIPO", 148.0, 153.0, "B.SilkS", 0.9, 0.16),
    ]

    return BoardDesign(
        project_name="r2mote-lite-carrier",
        title="R2Mote Lite Stage 1 Carrier Board",
        rev="1.0",
        comment1="ADR 0007 / Issue #12 - 90x60mm 2-Layer 1.6mm FR4 Starter for EasyEDA Pro",
        comment2="4MB WROOM-32 ONLY (NO WROVER) | True AN1149 Load-Sharing | Pololu U3V40F5 | >=60mm RF Split",
        width_mm=90.0,
        height_mm=60.0,
        corner_radius_mm=3.0,
        components=comps,
        keepouts=keepouts,
        board_texts=texts,
    )


def build_rx_board() -> BoardDesign:
    """Define R2Mote RX Stage 1 Carrier Board (72.0 x 50.0 mm, R=3.0 mm)."""
    esp_pins = _esp32_base_pins(
        {
            "3": "CAN_RX",         # GPIO36 (VP)
            "4": "DROID_RX_MCU",   # GPIO39 (VN)
            "7": "DROID_TX_MCU",   # GPIO32
            "9": "PWM1_MCU",       # GPIO25
            "10": "PWM2_MCU",      # GPIO26
            "12": "PWM4_MCU",      # GPIO14
            "15": "PWM3_MCU",      # GPIO13
            "26": "CAN_TX",        # GPIO4
            "31": None,            # GPIO19 unused on RX
        }
    )

    comps: List[ComponentInstance] = [
        # Mounting Holes (65.0 x 43.0 mm grid, 3.5 mm inset on 72.0 x 50.0 mm PCB)
        ComponentInstance("H1", "MountingHole", "M3_Hole", "NONE", "M3_NPTH", {}, (480.0, 40.0), (103.5, 103.5)),
        ComponentInstance("H2", "MountingHole", "M3_Hole", "NONE", "M3_NPTH", {}, (480.0, 60.0), (168.5, 103.5)),
        ComponentInstance("H3", "MountingHole", "M3_Hole", "NONE", "M3_NPTH", {}, (480.0, 80.0), (103.5, 146.5)),
        ComponentInstance("H4", "MountingHole", "M3_Hole", "NONE", "M3_NPTH", {}, (480.0, 100.0), (168.5, 146.5)),

        # Horizontal ESP32-DevKitC-32E (Left USB port flush at X=100, clear of M3 standoffs)
        ComponentInstance(
            "U1",
            "ESP32_DevKitC_38_H",
            "ESP32-WROOM-32_38Pin_4MB",
            "MODULE",
            "ESP32-DevKitC-32E (4MB WROOM-32, NO WROVER)",
            esp_pins,
            (80.0, 50.0),
            (125.28, 120.75),
            notes="2x 1x19 2.54mm female sockets (25.40mm row spacing); 4MB WROOM-32 ONLY — NO WROVER",
        ),

        # Top-Right ELRS 2.4GHz Receiver (22 x 14 mm courtyard/keepout)
        ComponentInstance(
            "J1",
            "ELRS_Module_1x04_V",
            "ELRS_2G4_RX",
            "MODULE",
            "RadioMaster XR1 / RP3 V2 / RP1 / RP2",
            {"1": "GND", "2": "+5V_SYS", "3": "ELRS_RX", "4": "ELRS_TX"},
            (190.0, 50.0),
            (163.5, 118.2),
            notes="Supports Diversity XR1/RP3 V2 or single-antenna RP1/RP2 ExpressLRS v4 RX",
        ),

        # Shared Unpopulated Display Headers (Top Strip)
        ComponentInstance(
            "J2",
            "Conn_01x04",
            "DISP_I2C_4P_DNP",
            "C124378",
            "PinHeader_1x04_P2.54mm",
            {"1": "GND", "2": "3V3_CARRIER", "3": "I2C_SCL", "4": "I2C_SDA"},
            (190.0, 85.0),
            (113.0, 102.2),
            dnp=True,
            notes="Shared 4-pin I2C OLED header",
        ),
        ComponentInstance(
            "J3",
            "Conn_01x08",
            "DISP_SPI_8P_DNP",
            "C124382",
            "PinHeader_1x08_P2.54mm",
            {
                "1": "GND",
                "2": "3V3_CARRIER",
                "3": "SPI_SCK",
                "4": "SPI_MOSI",
                "5": "DISP_RES",
                "6": "DISP_DC",
                "7": "DISP_CS",
                "8": "DISP_BLK",
            },
            (190.0, 115.0),
            (130.0, 102.2),
            dnp=True,
            notes="Shared 8-pin SPI IPS TFT header",
        ),

        # 7-30V Input Protection + Verified 30V+ Buck + Triple SS24 ORing + XC6220 + LM66100
        ComponentInstance(
            "J4",
            "Conn_01x02",
            "VIN_7_30V",
            "C124375",
            "PinHeader_1x02_P2.54mm / KF2510-2P",
            {"1": "VIN", "2": "GND"},
            (290.0, 45.0),
            (109.8, 147.8),
            notes="7-30V main droid battery input (12V / 24V 6S)",
        ),
        ComponentInstance(
            "D1",
            "D_TVS_SMB",
            "SMBJ30A",
            "C2925479",
            "SMBJ30A",
            {"1": "VIN", "2": "GND"},
            (290.0, 70.0),
            (103.8, 136.9),
            notes="600W unidirectional 30V TVS clamping inductive motor spikes",
        ),
        ComponentInstance(
            "Q1",
            "PMOS_SOT23",
            "DMP4025L",
            "C5337197",
            "DMP4025L-7 / SI2319",
            {"1": "VIN_GATE", "2": "VIN_PROT", "3": "VIN"},
            (290.0, 95.0),
            (109.0, 137.0),
            notes="40V P-MOSFET high-side reverse-polarity switch (Drain=VIN, Source=VIN_PROT)",
        ),
        ComponentInstance(
            "D2",
            "D_Zener_SOD123",
            "BZT52C12",
            "C19077410",
            "BZT52C12",
            {"1": "VIN_PROT", "2": "VIN_GATE"},
            (290.0, 120.0),
            (109.5, 140.2),
            notes="12V gate-source Zener clamp protecting Q1 V_GS up to 30V+",
        ),
        ComponentInstance(
            "R1",
            "R_0805",
            "47k",
            "C17713",
            "0805W8F4702T5E",
            {"1": "VIN_GATE", "2": "GND"},
            (290.0, 145.0),
            (109.5, 142.8),
            notes="Gate bias pull-down resistor for Q1",
        ),
        ComponentInstance(
            "U2",
            "Buck_30V_5V_3Pin",
            "Matek_BEC_6-30V_or_D24V22F5",
            "MODULE",
            "Matek Micro BEC 6-30V / Pololu D24V22F5 (#2858)",
            {"1": "VIN_PROT", "2": "GND", "3": "+5V_BUCK"},
            (290.0, 175.0),
            (163.5, 136.3),
            notes="Verified 30-36V synchronous 5.0V buck module (20V-max MINI560 strictly banned!)",
        ),
        ComponentInstance(
            "J5",
            "Conn_01x02",
            "EXT_5V_BEC_DNP",
            "C124375",
            "PinHeader_1x02_P2.54mm",
            {"1": "+5V_BEC", "2": "GND"},
            (290.0, 205.0),
            (115.6, 147.8),
            dnp=True,
            notes="Optional direct 5V BEC input",
        ),
        ComponentInstance(
            "D3",
            "D_Schottky_SMA",
            "SS24_BUCK",
            "C7420362",
            "SS24",
            {"2": "+5V_BUCK", "1": "+5V_SYS"},
            (290.0, 230.0),
            (115.5, 136.6),
            notes="Triple-ORing Schottky #1 (+5V_BUCK -> +5V_SYS)",
        ),
        ComponentInstance(
            "D4",
            "D_Schottky_SMA",
            "SS24_BEC",
            "C7420362",
            "SS24",
            {"2": "+5V_BEC", "1": "+5V_SYS"},
            (290.0, 255.0),
            (115.5, 139.8),
            notes="Triple-ORing Schottky #2 (+5V_BEC -> +5V_SYS)",
        ),
        ComponentInstance(
            "D5",
            "D_Schottky_SMA",
            "SS24_USB",
            "C7420362",
            "SS24",
            {"2": "EXT_5V", "1": "+5V_SYS"},
            (290.0, 280.0),
            (115.5, 143.0),
            notes="Triple-ORing Schottky #3 (DevKit EXT_5V -> +5V_SYS)",
        ),
        ComponentInstance(
            "U3",
            "XC6220B331MR",
            "XC6220B331MR-G",
            "C86534",
            "XC6220B331MR-G",
            {"1": "+5V_SYS", "3": "+5V_SYS", "2": "GND", "5": "3V3_CARRIER", "4": None},
            (290.0, 310.0),
            (121.0, 137.0),
            notes="Mandatory low-dropout 3.3V 1A CMOS LDO (AMS1117-3.3 banned)",
        ),
        ComponentInstance(
            "C1",
            "C_0805",
            "10uF",
            "C15850",
            "CL21A106KAYNNNE",
            {"1": "+5V_SYS", "2": "GND"},
            (290.0, 340.0),
            (121.0, 140.2),
            notes="LDO input capacitor",
        ),
        ComponentInstance(
            "C2",
            "C_0805",
            "10uF",
            "C15850",
            "CL21A106KAYNNNE",
            {"1": "3V3_CARRIER", "2": "GND"},
            (290.0, 365.0),
            (121.0, 142.4),
            notes="LDO output capacitor",
        ),
        ComponentInstance(
            "U4",
            "LM66100DCKR",
            "LM66100DCKR",
            "C2869734",
            "LM66100DCKR",
            {"1": "3V3_CARRIER", "3": "3V3_DEVKIT", "2": "GND", "6": "3V3_DEVKIT", "5": None, "4": None},
            (380.0, 45.0),
            (125.0, 137.0),
            notes="Ideal diode isolating 3V3_CARRIER from DevKit 3V3 during live USB diagnostics",
        ),
        ComponentInstance(
            "C3",
            "C_0805",
            "100nF",
            "C1711",
            "CL21B104KBCNNNC",
            {"1": "3V3_CARRIER", "2": "GND"},
            (380.0, 75.0),
            (125.0, 140.2),
            notes="Ideal diode bypass capacitor",
        ),

        # 11:1 VIN_PROT ADC Divider + 3.3V Clamp (rxVin_mV on GPIO34)
        ComponentInstance(
            "R2",
            "R_0805",
            "100k",
            "C17407",
            "0805W8F1003T5E",
            {"1": "VIN_PROT", "2": "ADC_PWR"},
            (380.0, 100.0),
            (103.8, 140.0),
            notes="11:1 droid battery sense upper resistor",
        ),
        ComponentInstance(
            "R3",
            "R_0805",
            "10k",
            "C17414",
            "0805W8F1002T5E",
            {"1": "ADC_PWR", "2": "GND"},
            (380.0, 125.0),
            (103.8, 142.2),
            notes="11:1 droid battery sense lower resistor",
        ),
        ComponentInstance(
            "C4",
            "C_0805",
            "100nF",
            "C1711",
            "CL21B104KBCNNNC",
            {"1": "ADC_PWR", "2": "GND"},
            (380.0, 150.0),
            (125.0, 142.4),
            notes="ADC_PWR RC filter capacitor",
        ),
        ComponentInstance(
            "D6",
            "D_Zener_SOD123",
            "BZT52C3V3",
            "C19077396",
            "BZT52C3V3",
            {"1": "ADC_PWR", "2": "GND"},
            (380.0, 175.0),
            (154.5, 105.8),
            notes="3.3V overvoltage clamp protecting GPIO34 up to 36V+",
        ),

        # Industrial CAN Bus Stage (SN65HVD230DR + PESD1CAN + 120R JP_TERM + 2x 4-pin Daisy-Chain)
        ComponentInstance(
            "U5",
            "SN65HVD230DR",
            "SN65HVD230DR",
            "C12084",
            "SN65HVD230DR",
            {
                "1": "CAN_TX",
                "4": "CAN_RX",
                "8": "CAN_RS",
                "2": "GND",
                "3": "3V3_CARRIER",
                "7": "CAN_H",
                "6": "CAN_L",
                "5": None,
            },
            (380.0, 210.0),
            (131.0, 138.0),
            notes="Onboard 3.3V ISO 11898-2 CAN transceiver",
        ),
        ComponentInstance(
            "C5",
            "C_0805",
            "100nF",
            "C1711",
            "CL21B104KBCNNNC",
            {"1": "3V3_CARRIER", "2": "GND"},
            (380.0, 245.0),
            (129.5, 142.0),
            notes="SN65HVD230DR VCC decoupling capacitor",
        ),
        ComponentInstance(
            "R4",
            "R_0805",
            "10k",
            "C17414",
            "0805W8F1002T5E",
            {"1": "CAN_TX", "2": "3V3_CARRIER"},
            (380.0, 270.0),
            (133.5, 142.0),
            notes="CAN_TX (GPIO4) pull-up holding bus recessive during reset",
        ),
        ComponentInstance(
            "R5",
            "R_0805",
            "10k",
            "C17414",
            "0805W8F1002T5E",
            {"1": "CAN_RX", "2": "3V3_CARRIER"},
            (380.0, 295.0),
            (137.5, 142.0),
            notes="CAN_RX (GPIO36 input-only) external pull-up",
        ),
        ComponentInstance(
            "R6",
            "R_0805",
            "4.7k",
            "C17673",
            "0805W8F4701T5E",
            {"1": "CAN_RS", "2": "GND"},
            (380.0, 320.0),
            (141.5, 142.0),
            notes="SN65HVD230DR RS slope/high-speed mode resistor to GND (0R-4.7k)",
        ),
        ComponentInstance(
            "D7",
            "PESD1CAN",
            "PESD1CAN",
            "C38838",
            "PESD1CAN,215",
            {"1": "CAN_L", "2": "CAN_H", "3": "GND"},
            (380.0, 345.0),
            (136.8, 137.2),
            notes="24V automotive bidirectional CAN bus ESD protection TVS",
        ),
        ComponentInstance(
            "JP1",
            "Conn_01x02",
            "JP_TERM_120R",
            "C124375",
            "PinHeader_1x02_P2.54mm",
            {"1": "CAN_H", "2": "CAN_TERM_MID"},
            (380.0, 375.0),
            (141.5, 136.8),
            notes="120-ohm CAN bus termination jumper (close at bus end, open mid-bus)",
        ),
        ComponentInstance(
            "R7",
            "R_0805",
            "120R",
            "C17437",
            "0805W8F1200T5E",
            {"1": "CAN_TERM_MID", "2": "CAN_L"},
            (380.0, 400.0),
            (141.5, 139.6),
            notes="120-ohm 1% CAN differential termination resistor",
        ),
        ComponentInstance(
            "J6",
            "Conn_01x04",
            "CAN_BUS_A",
            "C124378",
            "PinHeader_1x04_P2.54mm / JST-XH-4P",
            {"1": "CAN_H", "2": "CAN_L", "3": "GND", "4": None},
            (190.0, 155.0),
            (129.0, 147.8),
            notes="CAN daisy-chain port A (1:CAN_H 2:CAN_L 3:GND 4:NC)",
        ),
        ComponentInstance(
            "J7",
            "Conn_01x04",
            "CAN_BUS_B",
            "C124378",
            "PinHeader_1x04_P2.54mm / JST-XH-4P",
            {"1": "CAN_H", "2": "CAN_L", "3": "GND", "4": None},
            (190.0, 185.0),
            (140.0, 147.8),
            notes="CAN daisy-chain port B (1:CAN_H 2:CAN_L 3:GND 4:NC)",
        ),

        # 4-Pin Multi-Protocol Droid Serial (Reverse-Blocking 1N5819WS Schottky on DROID_RX)
        ComponentInstance(
            "J8",
            "Conn_01x04",
            "DROID_SERIAL_DNP",
            "C124378",
            "PinHeader_1x04_P2.54mm",
            {"1": "GND", "2": None, "3": "DROID_TX", "4": "DROID_RX_EXT"},
            (190.0, 215.0),
            (157.0, 147.8),
            dnp=True,
            notes="Universal 4-pin Droid Serial (R2Mote Framed UART / SBUS / IBUS / CRSF)",
        ),
        ComponentInstance(
            "R8",
            "R_0805",
            "220R",
            "C17557",
            "0805W8F2200T5E",
            {"1": "DROID_TX_MCU", "2": "DROID_TX"},
            (190.0, 245.0),
            (158.0, 144.8),
            notes="DROID_TX (GPIO32) series protection resistor",
        ),
        ComponentInstance(
            "D8",
            "D_Schottky_SOD323",
            "1N5819WS_RX",
            "C7202959",
            "1N5819WS / BAT54",
            {"1": "DROID_RX_EXT", "2": "DROID_RX_MCU"},
            (190.0, 270.0),
            (162.0, 144.8),
            notes="Reverse-blocking Schottky (Cathode=external RX pin, Anode=GPIO39) blocking 5V Mega TX",
        ),
        ComponentInstance(
            "R9",
            "R_0805",
            "10k",
            "C17414",
            "0805W8F1002T5E",
            {"1": "DROID_RX_MCU", "2": "3V3_CARRIER"},
            (190.0, 295.0),
            (159.2, 105.8),
            notes="10k pull-up to 3V3_CARRIER on GPIO39 anode side of D8",
        ),

        # 4x 3-Pin PWM Headers (CH1..CH4: GPIO25, 26, 13, 14; strictly isolated bussed V_PWM)
        ComponentInstance(
            "J9",
            "Conn_01x03_V",
            "PWM_CH1_DNP",
            "C124376",
            "PinHeader_1x03_P2.54mm",
            {"1": "GND", "2": "V_PWM", "3": "PWM1_SIG"},
            (480.0, 130.0),
            (145.9, 139.2),
            dnp=True,
            notes="PWM CH1 (GPIO25); center V_PWM bussed & strictly isolated from +5V_SYS",
        ),
        ComponentInstance(
            "J10",
            "Conn_01x03_V",
            "PWM_CH2_DNP",
            "C124376",
            "PinHeader_1x03_P2.54mm",
            {"1": "GND", "2": "V_PWM", "3": "PWM2_SIG"},
            (480.0, 155.0),
            (148.5, 139.2),
            dnp=True,
            notes="PWM CH2 (GPIO26); center V_PWM bussed & strictly isolated from +5V_SYS",
        ),
        ComponentInstance(
            "J11",
            "Conn_01x03_V",
            "PWM_CH3_DNP",
            "C124376",
            "PinHeader_1x03_P2.54mm",
            {"1": "GND", "2": "V_PWM", "3": "PWM3_SIG"},
            (480.0, 180.0),
            (151.1, 139.2),
            dnp=True,
            notes="PWM CH3 (GPIO13); center V_PWM bussed & strictly isolated from +5V_SYS",
        ),
        ComponentInstance(
            "J12",
            "Conn_01x03_V",
            "PWM_CH4_DNP",
            "C124376",
            "PinHeader_1x03_P2.54mm",
            {"1": "GND", "2": "V_PWM", "3": "PWM4_SIG"},
            (480.0, 205.0),
            (153.7, 139.2),
            dnp=True,
            notes="PWM CH4 (GPIO14); center V_PWM bussed & strictly isolated from +5V_SYS",
        ),
        ComponentInstance("R10", "R_0805", "10k", "C17414", "0805W8F1002T5E", {"1": "PWM1_MCU", "2": "GND"}, (480.0, 230.0), (109.5, 105.4), notes="PWM CH1 reset pull-down"),
        ComponentInstance("R11", "R_0805", "10k", "C17414", "0805W8F1002T5E", {"1": "PWM2_MCU", "2": "GND"}, (480.0, 250.0), (113.3, 105.4), notes="PWM CH2 reset pull-down"),
        ComponentInstance("R12", "R_0805", "10k", "C17414", "0805W8F1002T5E", {"1": "PWM3_MCU", "2": "GND"}, (480.0, 270.0), (117.1, 105.4), notes="PWM CH3 reset pull-down"),
        ComponentInstance("R13", "R_0805", "10k", "C17414", "0805W8F1002T5E", {"1": "PWM4_MCU", "2": "GND"}, (480.0, 290.0), (120.9, 105.4), notes="PWM CH4 reset pull-down"),
        ComponentInstance("R14", "R_0805", "220R", "C17557", "0805W8F2200T5E", {"1": "PWM1_MCU", "2": "PWM1_SIG"}, (480.0, 310.0), (124.7, 105.4), notes="PWM CH1 series resistor"),
        ComponentInstance("R15", "R_0805", "220R", "C17557", "0805W8F2200T5E", {"1": "PWM2_MCU", "2": "PWM2_SIG"}, (480.0, 330.0), (128.5, 105.4), notes="PWM CH2 series resistor"),
        ComponentInstance("R16", "R_0805", "220R", "C17557", "0805W8F2200T5E", {"1": "PWM3_MCU", "2": "PWM3_SIG"}, (480.0, 350.0), (132.3, 105.4), notes="PWM CH3 series resistor"),
        ComponentInstance("R17", "R_0805", "220R", "C17557", "0805W8F2200T5E", {"1": "PWM4_MCU", "2": "PWM4_SIG"}, (480.0, 370.0), (136.1, 105.4), notes="PWM CH4 series resistor"),

        # Shared Display Pull-Ups, Status LED, and BIND/WIFI Button
        ComponentInstance("R18", "R_0805", "4.7k", "C17673", "0805W8F4701T5E", {"1": "I2C_SCL", "2": "3V3_CARRIER"}, (190.0, 325.0), (139.9, 105.4), notes="I2C SCL pull-up"),
        ComponentInstance("R19", "R_0805", "4.7k", "C17673", "0805W8F4701T5E", {"1": "I2C_SDA", "2": "3V3_CARRIER"}, (190.0, 345.0), (154.0, 101.6), notes="I2C SDA pull-up"),
        ComponentInstance("R20", "R_0805", "10k", "C17414", "0805W8F1002T5E", {"1": "DISP_CS", "2": "3V3_CARRIER"}, (190.0, 365.0), (154.0, 103.7), notes="SPI display CS pull-up"),
        ComponentInstance("R21", "R_0805", "2.2k", "C17520", "0805W8F2201T5E", {"1": "LED_STATUS_MCU", "2": "LED_STATUS_A"}, (190.0, 385.0), (163.2, 101.8), notes="GPIO2 status LED resistor"),
        ComponentInstance("D9", "LED_0805", "LED_GREEN", "C2297", "KT-0805G", {"2": "LED_STATUS_A", "1": "GND"}, (190.0, 405.0), (163.2, 104.2), notes="GPIO2 status LED"),
        ComponentInstance("SW1", "SW_Tact_6x6mm", "BTN_BIND_WIFI", "C111374", "TS-1102-4316", {"1": "BTN_BIND_WIFI", "2": "GND"}, (480.0, 395.0), (147.0, 103.5), notes="BIND / WIFI button (GPIO35)"),
        ComponentInstance("R22", "R_0805", "10k", "C17414", "0805W8F1002T5E", {"1": "BTN_BIND_WIFI", "2": "3V3_CARRIER"}, (290.0, 390.0), (159.2, 103.7), notes="External 10k pull-up for GPIO35"),
        ComponentInstance("C6", "C_0805", "100nF", "C1711", "CL21B104KBCNNNC", {"1": "BTN_BIND_WIFI", "2": "GND"}, (290.0, 410.0), (159.2, 101.6), notes="Debounce capacitor for BTN_BIND_WIFI"),
    ]

    keepouts = [
        KeepoutZone("ESP32_ANTENNA_KEEPOUT", 149.8, 111.0, 155.2, 130.5, ("F.Cu", "B.Cu")),
        KeepoutZone("ELRS_ANTENNA_KEEPOUT", 157.0, 107.2, 170.0, 113.0, ("F.Cu", "B.Cu")),
    ]

    oval_slots = [
        OvalSlot("ZIP_CAN_LEFT", 121.0, 147.8, 4.0, 1.8),
        OvalSlot("ZIP_CAN_RIGHT", 148.0, 147.8, 4.0, 1.8),
    ]

    texts = [
        BoardText("R2MOTE RX CARRIER v1.0 (72x50mm)", 125.0, 100.6, "F.SilkS", 0.75, 0.14),
        BoardText("4MB WROOM-32 ONLY - NO WROVER / NO PSRAM (GPIO16/17)", 126.0, 134.2, "F.SilkS", 0.75, 0.14),
        BoardText("30V+ BUCK ONLY - NO MINI560! | NO AMS1117-3.3!", 145.0, 144.8, "F.SilkS", 0.72, 0.14),
    ]

    return BoardDesign(
        project_name="r2mote-rx-carrier",
        title="R2Mote RX Stage 1 Carrier Board",
        rev="1.0",
        comment1="ADR 0007 / Issue #12 - 72x50mm 2-Layer 1.6mm FR4 Starter for EasyEDA Pro",
        comment2="4MB WROOM-32 ONLY | 7-30V Prot + 30V+ Buck | SN65HVD230DR + PESD1CAN | Isolated V_PWM",
        width_mm=72.0,
        height_mm=50.0,
        corner_radius_mm=3.0,
        components=comps,
        keepouts=keepouts,
        oval_slots=oval_slots,
        board_texts=texts,
    )


def write_bom_csv(csv_path: Path, board: BoardDesign, syms: dict) -> None:
    """Export grouped Stage 1 BOM CSV with LCSC part numbers, footprints, DNP status, and build notes."""
    csv_path.parent.mkdir(parents=True, exist_ok=True)
    grouped: "OrderedDict[tuple, dict]" = OrderedDict()
    for comp in board.components:
        sym = syms[comp.sym_name]
        if not sym.in_bom:
            continue
        fp_short = sym.footprint.split(":")[1]
        populate = "DNP (Optional)" if comp.dnp else "Populate"
        key = (comp.value, fp_short, comp.lcsc, comp.mpn, populate)
        if key not in grouped:
            grouped[key] = {
                "refs": [],
                "value": comp.value,
                "footprint": fp_short,
                "lcsc": comp.lcsc,
                "mpn": comp.mpn,
                "populate": populate,
                "notes": comp.notes,
            }
        grouped[key]["refs"].append(comp.ref)

    with csv_path.open("w", newline="", encoding="utf-8") as f:
        writer = csv.writer(f, lineterminator="\n")
        writer.writerow(
            [
                "Designator",
                "Quantity",
                "Value",
                "Footprint",
                "LCSC_Part",
                "Manufacturer_Part_or_Module",
                "Stage1_Assembly",
                "Notes",
            ]
        )
        for item in grouped.values():
            writer.writerow(
                [
                    ",".join(item["refs"]),
                    len(item["refs"]),
                    item["value"],
                    item["footprint"],
                    item["lcsc"],
                    item["mpn"],
                    item["populate"],
                    item["notes"],
                ]
            )
        # Add 2x 1x19 female socket strips explicitly for U1
        writer.writerow(
            [
                "U1_SOCKETS",
                2,
                "PinSocket_1x19_P2.54mm",
                "PinSocket_1x19_P2.54mm",
                "C49661",
                "1x19P 2.54mm Female Header Socket Strip",
                "Populate",
                "Two 19-pin female header strips spaced at 25.40mm (1.00 in) for U1 ESP32-WROOM-32 DevKit",
            ]
        )


def main() -> None:
    fps = build_footprint_specs()
    syms = build_symbol_specs()
    add_oriented_footprints_and_symbols(fps, syms)

    lite = build_lite_board()
    rx = build_rx_board()

    write_board_project(HARDWARE_DIR / "r2mote-lite-carrier", lite, fps, syms)
    write_board_project(HARDWARE_DIR / "r2mote-rx-carrier", rx, fps, syms)

    write_bom_csv(HARDWARE_DIR / "bom" / "stage1-bom-lite.csv", lite, syms)
    write_bom_csv(HARDWARE_DIR / "bom" / "stage1-bom-rx.csv", rx, syms)

    # Print antenna separation check on Lite
    esp_ant = (121.0, 105.25)
    elrs_center = (171.5, 152.2)
    elrs_ant = (180.25, 152.2)
    print(
        f"[OK] Generated r2mote-lite-carrier ({len(lite.components)} items) | "
        f"ESP32->ELRS center={math.hypot(elrs_center[0]-esp_ant[0], elrs_center[1]-esp_ant[1]):.2f} mm, "
        f"ESP32->ELRS antenna={math.hypot(elrs_ant[0]-esp_ant[0], elrs_ant[1]-esp_ant[1]):.2f} mm"
    )
    print(f"[OK] Generated r2mote-rx-carrier ({len(rx.components)} items)")


if __name__ == "__main__":
    main()
