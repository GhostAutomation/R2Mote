#!/usr/bin/env python3
"""KiCad 8.0 S-expression symbol and footprint library primitives for R2Mote Stage 1."""

from __future__ import annotations

import math
import uuid
from dataclasses import dataclass, field
from typing import Dict, List, Optional, Tuple


def det_uuid(namespace: str, key: str) -> str:
    """Return a deterministic UUIDv5 string for reproducible KiCad files."""
    return str(uuid.uuid5(uuid.NAMESPACE_DNS, f"ghostautomation.r2mote.{namespace}.{key}"))


def fmt(val: float) -> str:
    """Format floating-point numbers cleanly for KiCad S-expressions."""
    if abs(val) < 1e-9:
        val = 0.0
    s = f"{val:.6f}".rstrip("0").rstrip(".")
    return s if s else "0"


@dataclass(frozen=True)
class PadSpec:
    number: str
    pad_type: str  # "thru_hole", "smd", "np_thru_hole"
    shape: str     # "circle", "rect", "oval"
    x: float
    y: float
    w: float
    h: float
    drill: float = 0.0


@dataclass(frozen=True)
class FootprintSpec:
    name: str
    attr: str  # "smd", "through_hole", "exclude_from_pos_files exclude_from_bom"
    pads: Tuple[PadSpec, ...]
    crtyd: Tuple[float, float, float, float]  # (x0, y0, x1, y1) around origin
    fab_rect: Optional[Tuple[float, float, float, float]] = None
    silk_rect: Optional[Tuple[float, float, float, float]] = None
    silk_texts: Tuple[Tuple[str, float, float, float], ...] = ()  # (text, x, y, size)
    ref_pos: Tuple[float, float] = (0.0, -2.5)
    val_pos: Tuple[float, float] = (0.0, 2.5)
    is_circle_crtyd: bool = False


@dataclass(frozen=True)
class PinSpec:
    number: str
    name: str
    side: str  # "left" or "right"
    index: int  # 0-based vertical slot index along that side


@dataclass(frozen=True)
class SymbolSpec:
    name: str
    ref_prefix: str
    footprint: str
    pins: Tuple[PinSpec, ...]
    width: float = 10.16
    in_bom: bool = True


ESP32_LEFT_PINS: List[Tuple[str, str]] = [
    ("1", "3V3"),
    ("2", "EN"),
    ("3", "VP_GPIO36"),
    ("4", "VN_GPIO39"),
    ("5", "GPIO34"),
    ("6", "GPIO35"),
    ("7", "GPIO32"),
    ("8", "GPIO33"),
    ("9", "GPIO25"),
    ("10", "GPIO26"),
    ("11", "GPIO27"),
    ("12", "GPIO14"),
    ("13", "MTDI_GPIO12"),
    ("14", "GND_L"),
    ("15", "GPIO13"),
    ("16", "SD2_GPIO9"),
    ("17", "SD3_GPIO10"),
    ("18", "CMD_GPIO11"),
    ("19", "EXT_5V"),
]

# Right header top-to-bottom on physical DevKitC V4 (numbered 38 down to 20 CCW)
ESP32_RIGHT_TOP_TO_BOTTOM: List[Tuple[str, str]] = [
    ("38", "GND_R1"),
    ("37", "GPIO23"),
    ("36", "GPIO22"),
    ("35", "TXD0_GPIO1"),
    ("34", "RXD0_GPIO3"),
    ("33", "GPIO21"),
    ("32", "GND_R2"),
    ("31", "GPIO19"),
    ("30", "GPIO18"),
    ("29", "GPIO5"),
    ("28", "GPIO17"),
    ("27", "GPIO16"),
    ("26", "GPIO4"),
    ("25", "BOOT_GPIO0"),
    ("24", "GPIO2"),
    ("23", "MTDO_GPIO15"),
    ("22", "SD1_GPIO8"),
    ("21", "SD0_GPIO7"),
    ("20", "CLK_GPIO6"),
]

HW244_LEFT_PINS: List[Tuple[str, str]] = [
    ("1", "TXO"),
    ("2", "RXI"),
    ("3", "RST1"),
    ("4", "GND1"),
    ("5", "D2"),
    ("6", "D3"),
    ("7", "D4"),
    ("8", "D5"),
    ("9", "D6"),
    ("10", "D7"),
    ("11", "D8"),
    ("12", "D9_INT"),
]

HW244_RIGHT_TOP_TO_BOTTOM: List[Tuple[str, str]] = [
    ("24", "RAW_VBUS5V"),
    ("23", "GND2"),
    ("22", "RST2"),
    ("21", "VCC_3V3"),
    ("20", "A3"),
    ("19", "A2"),
    ("18", "A1"),
    ("17", "A0"),
    ("16", "D13_SCK"),
    ("15", "D12_MISO"),
    ("14", "D11_MOSI"),
    ("13", "D10_SS"),
]


def build_footprint_specs() -> Dict[str, FootprintSpec]:
    """Return all custom footprints for r2mote.pretty."""
    specs: Dict[str, FootprintSpec] = {}

    # 1. ESP32-DevKitC V4 38-pin (25.40 mm row spacing, 2x19 @ 2.54 mm)
    esp_pads: List[PadSpec] = []
    for idx, (num, _) in enumerate(ESP32_LEFT_PINS):
        y = -22.86 + idx * 2.54
        esp_pads.append(
            PadSpec(num, "thru_hole", "rect" if num == "1" else "circle", -12.70, y, 1.7, 1.7, 1.0)
        )
    for idx, (num, _) in enumerate(ESP32_RIGHT_TOP_TO_BOTTOM):
        y = -22.86 + idx * 2.54
        esp_pads.append(PadSpec(num, "thru_hole", "circle", 12.70, y, 1.7, 1.7, 1.0))

    specs["ESP32_DevKitC_38"] = FootprintSpec(
        name="ESP32_DevKitC_38",
        attr="through_hole",
        pads=tuple(esp_pads),
        crtyd=(-13.95, -28.80, 13.95, 25.00),
        fab_rect=(-13.95, -29.12, 13.95, 25.28),
        silk_rect=(-14.10, -24.20, 14.10, 24.40),
        silk_texts=(
            ("ANTENNA KEEP CLEAR", 0.0, -26.5, 0.9),
            ("USB PORT", 0.0, 23.2, 0.9),
            ("4MB WROOM-32 ONLY", 0.0, -4.0, 0.9),
            ("NO WROVER / NO PSRAM", 0.0, 0.0, 0.9),
        ),
        ref_pos=(0.0, -25.2),
        val_pos=(0.0, 4.0),
    )

    # 2. HW-244 MAX3421E Mini USB Host Shield 2.0 (2x12 @ 2.54mm, 15.24mm row spacing)
    hw_pads: List[PadSpec] = []
    for idx, (num, _) in enumerate(HW244_LEFT_PINS):
        y = -13.97 + idx * 2.54
        hw_pads.append(
            PadSpec(num, "thru_hole", "rect" if num == "1" else "circle", -7.62, y, 1.7, 1.7, 1.0)
        )
    for idx, (num, _) in enumerate(HW244_RIGHT_TOP_TO_BOTTOM):
        y = -13.97 + idx * 2.54
        hw_pads.append(PadSpec(num, "thru_hole", "circle", 7.62, y, 1.7, 1.7, 1.0))

    specs["HW244_MAX3421E"] = FootprintSpec(
        name="HW244_MAX3421E",
        attr="through_hole",
        pads=tuple(hw_pads),
        crtyd=(-9.10, -16.20, 9.10, 16.20),
        fab_rect=(-9.00, -19.50, 9.00, 16.50),
        silk_rect=(-9.00, -15.60, 9.00, 15.80),
        silk_texts=(
            ("USB-A HOST", 0.0, -14.2, 0.85),
            ("CUT 3V3 VBUS JPR", 0.0, 0.0, 0.8),
        ),
        ref_pos=(0.0, -16.8),
        val_pos=(0.0, 4.0),
    )

    # 3. ELRS 2.4GHz Module 1x4 (22.0 x 14.0 mm courtyard/keepout)
    elrs_pads = (
        PadSpec("1", "thru_hole", "rect", -9.0, -3.81, 1.7, 1.7, 1.0),
        PadSpec("2", "thru_hole", "circle", -9.0, -1.27, 1.7, 1.7, 1.0),
        PadSpec("3", "thru_hole", "circle", -9.0, 1.27, 1.7, 1.7, 1.0),
        PadSpec("4", "thru_hole", "circle", -9.0, 3.81, 1.7, 1.7, 1.0),
    )
    specs["ELRS_Module_1x04"] = FootprintSpec(
        name="ELRS_Module_1x04",
        attr="through_hole",
        pads=elrs_pads,
        crtyd=(-11.0, -7.0, 11.0, 7.0),
        fab_rect=(-10.8, -6.8, 10.8, 6.8),
        silk_rect=(-10.8, -6.8, 10.8, 6.8),
        silk_texts=(
            ("ELRS 2.4GHz", 1.5, -2.0, 0.9),
            ("ANT ->", 4.5, 2.0, 0.9),
        ),
        ref_pos=(1.5, -5.2),
        val_pos=(1.5, 5.2),
    )

    # 4. TP4056 + DW01A module (03962A, 17.2 x 25.6 mm)
    specs["TP4056_03962A"] = FootprintSpec(
        name="TP4056_03962A",
        attr="through_hole",
        pads=(
            PadSpec("1", "thru_hole", "rect", -6.35, -11.0, 1.8, 1.8, 1.0),    # IN+
            PadSpec("2", "thru_hole", "circle", 6.35, -11.0, 1.8, 1.8, 1.0),   # IN-
            PadSpec("3", "thru_hole", "circle", -2.54, 11.0, 1.8, 1.8, 1.0),   # B+
            PadSpec("4", "thru_hole", "circle", 2.54, 11.0, 1.8, 1.8, 1.0),    # B-
            PadSpec("5", "thru_hole", "circle", -6.80, 11.0, 1.8, 1.8, 1.0),   # OUT+
            PadSpec("6", "thru_hole", "circle", 6.80, 11.0, 1.8, 1.8, 1.0),    # OUT-
        ),
        crtyd=(-8.6, -12.8, 8.6, 12.8),
        fab_rect=(-8.5, -12.7, 8.5, 12.7),
        silk_rect=(-8.5, -12.7, 8.5, 12.7),
        silk_texts=(
            ("IN+", -4.2, -9.0, 0.8),
            ("IN-", 4.2, -9.0, 0.8),
            ("TP4056 03962A", 0.0, 0.0, 0.9),
            ("O+ B+ B- O-", 0.0, 8.6, 0.8),
        ),
        ref_pos=(0.0, -4.0),
        val_pos=(0.0, 4.0),
    )

    # 5. Pololu U3V40F5 5V synchronous boost (15.2 x 11.4 mm)
    specs["Pololu_U3V40F5"] = FootprintSpec(
        name="Pololu_U3V40F5",
        attr="through_hole",
        pads=(
            PadSpec("1", "thru_hole", "rect", -5.5, -2.54, 1.7, 1.7, 1.0),
            PadSpec("2", "thru_hole", "circle", -5.5, 0.0, 1.7, 1.7, 1.0),
            PadSpec("3", "thru_hole", "circle", -5.5, 2.54, 1.7, 1.7, 1.0),
        ),
        crtyd=(-7.6, -5.7, 7.6, 5.7),
        fab_rect=(-7.5, -5.6, 7.5, 5.6),
        silk_rect=(-7.5, -5.6, 7.5, 5.6),
        silk_texts=(("U3V40F5 5V", 1.5, 0.0, 0.85),),
        ref_pos=(1.5, -3.5),
        val_pos=(1.5, 3.5),
    )

    # 6. Matek Micro BEC 6-30V (14x10mm) / Pololu D24V22F5 (17.8x12.7mm) 3-pin 30V+ 5V Buck
    specs["Buck_30V_5V_3Pin"] = FootprintSpec(
        name="Buck_30V_5V_3Pin",
        attr="through_hole",
        pads=(
            PadSpec("1", "thru_hole", "rect", -6.0, -2.54, 1.7, 1.7, 1.0),
            PadSpec("2", "thru_hole", "circle", -6.0, 0.0, 1.7, 1.7, 1.0),
            PadSpec("3", "thru_hole", "circle", -6.0, 2.54, 1.7, 1.7, 1.0),
        ),
        crtyd=(-8.0, -6.5, 8.0, 6.5),
        fab_rect=(-7.9, -6.35, 7.9, 6.35),
        silk_rect=(-7.9, -6.35, 7.9, 6.35),
        silk_texts=(
            ("30V+ BUCK ONLY", 1.2, -1.5, 0.75),
            ("NO MINI560!", 1.2, 1.5, 0.8),
        ),
        ref_pos=(1.2, -4.5),
        val_pos=(1.2, 4.5),
    )

    # 7. Keystone 1043 / 1042 / BH-18650-1P (77.0 x 21.0 mm)
    specs["BH_18650_1P"] = FootprintSpec(
        name="BH_18650_1P",
        attr="through_hole",
        pads=(
            PadSpec("1", "thru_hole", "rect", -35.8, 0.0, 3.0, 2.4, 1.5),
            PadSpec("2", "thru_hole", "circle", 35.8, 0.0, 3.0, 2.4, 1.5),
        ),
        crtyd=(-38.5, -10.5, 38.5, 10.5),
        fab_rect=(-38.5, -10.35, 38.5, 10.35),
        silk_rect=(-38.5, -10.35, 38.5, 10.35),
        silk_texts=(
            ("+ BUTTON TOP +", -22.0, 0.0, 1.2),
            ("- FLAT NEG -", 22.0, 0.0, 1.2),
            ("18650 1S HOLDER (POPULATE ONE BATTERY CONN ONLY)", 0.0, -6.5, 0.95),
        ),
        ref_pos=(0.0, 6.5),
        val_pos=(0.0, 8.5),
    )

    # 8. JST-PH 2-pin Right-Angle (S2B-PH-K-S, 2.0mm pitch, 6.0 x 7.6 mm)
    specs["JST_PH_2_RA"] = FootprintSpec(
        name="JST_PH_2_RA",
        attr="through_hole",
        pads=(
            PadSpec("1", "thru_hole", "rect", -1.0, 0.0, 1.35, 1.7, 0.8),
            PadSpec("2", "thru_hole", "circle", 1.0, 0.0, 1.35, 1.7, 0.8),
        ),
        crtyd=(-3.0, -2.0, 3.0, 5.6),
        fab_rect=(-2.95, -1.9, 2.95, 5.5),
        silk_rect=(-2.95, -1.9, 2.95, 5.5),
        silk_texts=(("+", -2.2, -0.5, 1.0), ("-", 2.2, -0.5, 1.0)),
        ref_pos=(0.0, -3.0),
        val_pos=(0.0, 4.0),
    )

    # 9. Generic 2.54mm 1xN THT headers (N = 2, 3, 4, 8)
    for n in (2, 3, 4, 8):
        span = (n - 1) * 2.54
        pads = tuple(
            PadSpec(
                str(i + 1),
                "thru_hole",
                "rect" if i == 0 else "circle",
                -span / 2.0 + i * 2.54,
                0.0,
                1.7,
                1.7,
                1.0,
            )
            for i in range(n)
        )
        half_w = span / 2.0 + 1.40
        specs[f"PinHeader_1x0{n}_P2.54mm"] = FootprintSpec(
            name=f"PinHeader_1x0{n}_P2.54mm",
            attr="through_hole",
            pads=pads,
            crtyd=(-half_w, -1.40, half_w, 1.40),
            fab_rect=(-half_w + 0.1, -1.27, half_w - 0.1, 1.27),
            silk_rect=(-half_w + 0.1, -1.30, half_w - 0.1, 1.30),
            ref_pos=(0.0, -2.2),
            val_pos=(0.0, 2.2),
        )

    # 10. Slide Switch SS-12D00 (3-pin 2.54mm)
    specs["SW_Slide_SS12D00"] = FootprintSpec(
        name="SW_Slide_SS12D00",
        attr="through_hole",
        pads=(
            PadSpec("1", "thru_hole", "rect", -2.54, 0.0, 1.6, 1.6, 1.0),
            PadSpec("2", "thru_hole", "circle", 0.0, 0.0, 1.6, 1.6, 1.0),
            PadSpec("3", "thru_hole", "circle", 2.54, 0.0, 1.6, 1.6, 1.0),
        ),
        crtyd=(-4.4, -2.1, 4.4, 2.1),
        fab_rect=(-4.3, -2.0, 4.3, 2.0),
        silk_rect=(-4.3, -2.0, 4.3, 2.0),
        ref_pos=(0.0, -2.9),
        val_pos=(0.0, 2.9),
    )

    # 11. 6x6mm Tactile Switch (2-pin 6.5mm span)
    specs["SW_Tact_6x6mm"] = FootprintSpec(
        name="SW_Tact_6x6mm",
        attr="through_hole",
        pads=(
            PadSpec("1", "thru_hole", "rect", -3.25, 0.0, 1.7, 1.7, 1.0),
            PadSpec("2", "thru_hole", "circle", 3.25, 0.0, 1.7, 1.7, 1.0),
        ),
        crtyd=(-4.4, -3.2, 4.4, 3.2),
        fab_rect=(-3.0, -3.0, 3.0, 3.0),
        silk_rect=(-4.35, -3.0, 4.35, 3.0),
        ref_pos=(0.0, -4.0),
        val_pos=(0.0, 4.0),
    )

    # 12. SMD Packages: SOT-23, SOT-23-5, SC-70-6, SOIC-8
    specs["SOT-23"] = FootprintSpec(
        name="SOT-23",
        attr="smd",
        pads=(
            PadSpec("1", "smd", "rect", -0.95, 1.1, 0.6, 0.8),
            PadSpec("2", "smd", "rect", 0.95, 1.1, 0.6, 0.8),
            PadSpec("3", "smd", "rect", 0.0, -1.1, 0.6, 0.8),
        ),
        crtyd=(-1.6, -1.7, 1.6, 1.7),
        fab_rect=(-1.45, -0.65, 1.45, 0.65),
        ref_pos=(0.0, -2.4),
        val_pos=(0.0, 2.4),
    )

    specs["SOT-23-5"] = FootprintSpec(
        name="SOT-23-5",
        attr="smd",
        pads=(
            PadSpec("1", "smd", "rect", -0.95, 1.1, 0.6, 0.8),
            PadSpec("2", "smd", "rect", 0.0, 1.1, 0.6, 0.8),
            PadSpec("3", "smd", "rect", 0.95, 1.1, 0.6, 0.8),
            PadSpec("4", "smd", "rect", 0.95, -1.1, 0.6, 0.8),
            PadSpec("5", "smd", "rect", -0.95, -1.1, 0.6, 0.8),
        ),
        crtyd=(-1.7, -1.7, 1.7, 1.7),
        fab_rect=(-1.45, -0.8, 1.45, 0.8),
        ref_pos=(0.0, -2.4),
        val_pos=(0.0, 2.4),
    )

    specs["SC-70-6"] = FootprintSpec(
        name="SC-70-6",
        attr="smd",
        pads=(
            PadSpec("1", "smd", "rect", -0.65, 0.95, 0.38, 0.7),
            PadSpec("2", "smd", "rect", 0.0, 0.95, 0.38, 0.7),
            PadSpec("3", "smd", "rect", 0.65, 0.95, 0.38, 0.7),
            PadSpec("4", "smd", "rect", 0.65, -0.95, 0.38, 0.7),
            PadSpec("5", "smd", "rect", 0.0, -0.95, 0.38, 0.7),
            PadSpec("6", "smd", "rect", -0.65, -0.95, 0.38, 0.7),
        ),
        crtyd=(-1.35, -1.5, 1.35, 1.5),
        fab_rect=(-1.0, -0.625, 1.0, 0.625),
        ref_pos=(0.0, -2.2),
        val_pos=(0.0, 2.2),
    )

    specs["SOIC-8"] = FootprintSpec(
        name="SOIC-8",
        attr="smd",
        pads=(
            PadSpec("1", "smd", "rect", -2.7, -1.905, 1.5, 0.6),
            PadSpec("2", "smd", "rect", -2.7, -0.635, 1.5, 0.6),
            PadSpec("3", "smd", "rect", -2.7, 0.635, 1.5, 0.6),
            PadSpec("4", "smd", "rect", -2.7, 1.905, 1.5, 0.6),
            PadSpec("5", "smd", "rect", 2.7, 1.905, 1.5, 0.6),
            PadSpec("6", "smd", "rect", 2.7, 0.635, 1.5, 0.6),
            PadSpec("7", "smd", "rect", 2.7, -0.635, 1.5, 0.6),
            PadSpec("8", "smd", "rect", 2.7, -1.905, 1.5, 0.6),
        ),
        crtyd=(-3.7, -2.7, 3.7, 2.7),
        fab_rect=(-1.95, -2.45, 1.95, 2.45),
        silk_rect=(-1.6, -2.5, 1.6, 2.5),
        ref_pos=(0.0, -3.4),
        val_pos=(0.0, 3.4),
    )

    # 13. SMD Diodes & Passives (Pin 1 = K [Cathode], Pin 2 = A [Anode] for diodes/LEDs)
    specs["D_SMA"] = FootprintSpec(
        name="D_SMA",
        attr="smd",
        pads=(
            PadSpec("1", "smd", "rect", -2.0, 0.0, 1.5, 1.7),
            PadSpec("2", "smd", "rect", 2.0, 0.0, 1.5, 1.7),
        ),
        crtyd=(-3.0, -1.5, 3.0, 1.5),
        fab_rect=(-2.15, -1.3, 2.15, 1.3),
        silk_texts=(("K", -3.4, 0.0, 0.7),),
        ref_pos=(0.0, -2.1),
        val_pos=(0.0, 2.1),
    )

    specs["D_SMB"] = FootprintSpec(
        name="D_SMB",
        attr="smd",
        pads=(
            PadSpec("1", "smd", "rect", -2.15, 0.0, 1.6, 2.2),
            PadSpec("2", "smd", "rect", 2.15, 0.0, 1.6, 2.2),
        ),
        crtyd=(-3.2, -2.0, 3.2, 2.0),
        fab_rect=(-2.3, -1.8, 2.3, 1.8),
        silk_texts=(("K", -3.6, 0.0, 0.7),),
        ref_pos=(0.0, -2.6),
        val_pos=(0.0, 2.6),
    )

    specs["D_SOD-123"] = FootprintSpec(
        name="D_SOD-123",
        attr="smd",
        pads=(
            PadSpec("1", "smd", "rect", -1.65, 0.0, 0.9, 1.2),
            PadSpec("2", "smd", "rect", 1.65, 0.0, 0.9, 1.2),
        ),
        crtyd=(-2.35, -0.95, 2.35, 0.95),
        fab_rect=(-1.35, -0.8, 1.35, 0.8),
        silk_texts=(("K", -2.7, 0.0, 0.65),),
        ref_pos=(0.0, -1.6),
        val_pos=(0.0, 1.6),
    )

    specs["D_SOD-323"] = FootprintSpec(
        name="D_SOD-323",
        attr="smd",
        pads=(
            PadSpec("1", "smd", "rect", -1.15, 0.0, 0.7, 0.9),
            PadSpec("2", "smd", "rect", 1.15, 0.0, 0.7, 0.9),
        ),
        crtyd=(-1.75, -0.8, 1.75, 0.8),
        fab_rect=(-0.85, -0.65, 0.85, 0.65),
        silk_texts=(("K", -2.1, 0.0, 0.65),),
        ref_pos=(0.0, -1.4),
        val_pos=(0.0, 1.4),
    )

    for fp_name in ("R_0805", "C_0805", "Fuse_0805", "LED_0805"):
        specs[fp_name] = FootprintSpec(
            name=fp_name,
            attr="smd",
            pads=(
                PadSpec("1", "smd", "rect", -0.95, 0.0, 1.0, 1.3),
                PadSpec("2", "smd", "rect", 0.95, 0.0, 1.0, 1.3),
            ),
            crtyd=(-1.7, -0.95, 1.7, 0.95),
            fab_rect=(-1.0, -0.625, 1.0, 0.625),
            silk_texts=(("K", -2.1, 0.0, 0.65),) if fp_name == "LED_0805" else (),
            ref_pos=(0.0, -1.55),
            val_pos=(0.0, 1.55),
        )

    specs["C_1206"] = FootprintSpec(
        name="C_1206",
        attr="smd",
        pads=(
            PadSpec("1", "smd", "rect", -1.45, 0.0, 1.1, 1.7),
            PadSpec("2", "smd", "rect", 1.45, 0.0, 1.1, 1.7),
        ),
        crtyd=(-2.25, -1.15, 2.25, 1.15),
        fab_rect=(-1.6, -0.8, 1.6, 0.8),
        ref_pos=(0.0, -1.8),
        val_pos=(0.0, 1.8),
    )

    specs["TestPoint_Pad_1.5mm"] = FootprintSpec(
        name="TestPoint_Pad_1.5mm",
        attr="smd exclude_from_pos_files",
        pads=(PadSpec("1", "smd", "circle", 0.0, 0.0, 1.5, 1.5),),
        crtyd=(-1.0, -1.0, 1.0, 1.0),
        ref_pos=(0.0, -1.6),
        val_pos=(0.0, 1.6),
    )

    specs["MountingHole_3.2mm_M3"] = FootprintSpec(
        name="MountingHole_3.2mm_M3",
        attr="exclude_from_pos_files exclude_from_bom",
        pads=(PadSpec("", "np_thru_hole", "circle", 0.0, 0.0, 3.2, 3.2, 3.2),),
        crtyd=(-3.1, -3.1, 3.1, 3.1),
        ref_pos=(0.0, -4.0),
        val_pos=(0.0, 4.0),
        is_circle_crtyd=True,
    )

    return specs


def render_kicad_mod(fp: FootprintSpec) -> str:
    """Render a standalone KiCad 8 .kicad_mod file."""
    lines = [
        f'(footprint "{fp.name}" (version 20240108) (generator "pcbnew") (generator_version "8.0") (layer "F.Cu")',
        f'  (property "Reference" "REF**" (at {fmt(fp.ref_pos[0])} {fmt(fp.ref_pos[1])} 0) (layer "F.SilkS") (effects (font (size 0.8 0.8) (thickness 0.15))))',
        f'  (property "Value" "{fp.name}" (at {fmt(fp.val_pos[0])} {fmt(fp.val_pos[1])} 0) (layer "F.Fab") (effects (font (size 0.8 0.8) (thickness 0.15))))',
        f'  (attr {fp.attr})',
    ]
    if fp.is_circle_crtyd:
        r = fp.crtyd[2]
        lines.append(
            f'  (fp_circle (center 0 0) (end {fmt(r)} 0) (stroke (width 0.05) (type default)) (fill none) (layer "F.CrtYd"))'
        )
        lines.append(
            f'  (fp_circle (center 0 0) (end {fmt(r)} 0) (stroke (width 0.05) (type default)) (fill none) (layer "B.CrtYd"))'
        )
        lines.append(
            f'  (fp_circle (center 0 0) (end 3.0 0) (stroke (width 0.12) (type default)) (fill none) (layer "F.SilkS"))'
        )
        lines.append(
            f'  (fp_circle (center 0 0) (end 3.0 0) (stroke (width 0.12) (type default)) (fill none) (layer "B.SilkS"))'
        )
    else:
        x0, y0, x1, y1 = fp.crtyd
        lines.append(
            f'  (fp_rect (start {fmt(x0)} {fmt(y0)}) (end {fmt(x1)} {fmt(y1)}) (stroke (width 0.05) (type default)) (fill none) (layer "F.CrtYd"))'
        )
    if fp.fab_rect:
        x0, y0, x1, y1 = fp.fab_rect
        lines.append(
            f'  (fp_rect (start {fmt(x0)} {fmt(y0)}) (end {fmt(x1)} {fmt(y1)}) (stroke (width 0.1) (type default)) (fill none) (layer "F.Fab"))'
        )
    if fp.silk_rect:
        x0, y0, x1, y1 = fp.silk_rect
        lines.append(
            f'  (fp_rect (start {fmt(x0)} {fmt(y0)}) (end {fmt(x1)} {fmt(y1)}) (stroke (width 0.12) (type default)) (fill none) (layer "F.SilkS"))'
        )
    for txt, tx, ty, tsz in fp.silk_texts:
        lines.append(
            f'  (fp_text user "{txt}" (at {fmt(tx)} {fmt(ty)} 0) (layer "F.SilkS") (effects (font (size {fmt(tsz)} {fmt(tsz)}) (thickness 0.15))))'
        )
    for pad in fp.pads:
        if pad.pad_type == "smd":
            layers = '"F.Cu" "F.Paste" "F.Mask"'
            drill_str = ""
        else:
            layers = '"*.Cu" "*.Mask"'
            drill_str = f" (drill {fmt(pad.drill)})"
        lines.append(
            f'  (pad "{pad.number}" {pad.pad_type} {pad.shape} (at {fmt(pad.x)} {fmt(pad.y)}) (size {fmt(pad.w)} {fmt(pad.h)}){drill_str} (layers {layers}))'
        )
    lines.append(")")
    return "\n".join(lines) + "\n"


def build_symbol_specs() -> Dict[str, SymbolSpec]:
    """Return all schematic library symbols."""
    syms: Dict[str, SymbolSpec] = {}

    # ESP32_DevKitC_38
    esp_pins: List[PinSpec] = []
    for idx, (num, name) in enumerate(ESP32_LEFT_PINS):
        esp_pins.append(PinSpec(num, name, "left", idx))
    for idx, (num, name) in enumerate(ESP32_RIGHT_TOP_TO_BOTTOM):
        esp_pins.append(PinSpec(num, name, "right", idx))
    syms["ESP32_DevKitC_38"] = SymbolSpec(
        "ESP32_DevKitC_38", "U", "r2mote:ESP32_DevKitC_38", tuple(esp_pins), width=30.48
    )

    # HW244_MAX3421E
    hw_pins: List[PinSpec] = []
    for idx, (num, name) in enumerate(HW244_LEFT_PINS):
        hw_pins.append(PinSpec(num, name, "left", idx))
    for idx, (num, name) in enumerate(HW244_RIGHT_TOP_TO_BOTTOM):
        hw_pins.append(PinSpec(num, name, "right", idx))
    syms["HW244_MAX3421E"] = SymbolSpec(
        "HW244_MAX3421E", "U", "r2mote:HW244_MAX3421E", tuple(hw_pins), width=25.40
    )

    # ELRS_Module_1x04
    syms["ELRS_Module_1x04"] = SymbolSpec(
        "ELRS_Module_1x04",
        "J",
        "r2mote:ELRS_Module_1x04",
        (
            PinSpec("1", "GND", "left", 0),
            PinSpec("2", "5V", "left", 1),
            PinSpec("3", "TX_TO_ESP_RX", "left", 2),
            PinSpec("4", "RX_FROM_ESP_TX", "left", 3),
        ),
        width=17.78,
    )

    # TP4056_03962A
    syms["TP4056_03962A"] = SymbolSpec(
        "TP4056_03962A",
        "U",
        "r2mote:TP4056_03962A",
        (
            PinSpec("1", "IN+", "left", 0),
            PinSpec("2", "IN-", "left", 1),
            PinSpec("3", "B+", "right", 0),
            PinSpec("4", "B-", "right", 1),
            PinSpec("5", "OUT+", "right", 2),
            PinSpec("6", "OUT-", "right", 3),
        ),
        width=15.24,
    )

    # Pololu_U3V40F5
    syms["Pololu_U3V40F5"] = SymbolSpec(
        "Pololu_U3V40F5",
        "U",
        "r2mote:Pololu_U3V40F5",
        (
            PinSpec("1", "VIN", "left", 0),
            PinSpec("2", "GND", "left", 1),
            PinSpec("3", "VOUT_5V", "right", 0),
        ),
        width=15.24,
    )

    # Buck_30V_5V_3Pin
    syms["Buck_30V_5V_3Pin"] = SymbolSpec(
        "Buck_30V_5V_3Pin",
        "U",
        "r2mote:Buck_30V_5V_3Pin",
        (
            PinSpec("1", "VIN_7_30V", "left", 0),
            PinSpec("2", "GND", "left", 1),
            PinSpec("3", "VOUT_5V", "right", 0),
        ),
        width=17.78,
    )

    # XC6220B331MR-G (SOT-23-5)
    syms["XC6220B331MR"] = SymbolSpec(
        "XC6220B331MR",
        "U",
        "r2mote:SOT-23-5",
        (
            PinSpec("1", "VIN", "left", 0),
            PinSpec("3", "CE", "left", 1),
            PinSpec("2", "VSS", "left", 2),
            PinSpec("5", "VOUT", "right", 0),
            PinSpec("4", "NC", "right", 2),
        ),
        width=15.24,
    )

    # LM66100DCKR (SC-70-6)
    syms["LM66100DCKR"] = SymbolSpec(
        "LM66100DCKR",
        "U",
        "r2mote:SC-70-6",
        (
            PinSpec("1", "VIN", "left", 0),
            PinSpec("3", "CE", "left", 1),
            PinSpec("2", "GND", "left", 2),
            PinSpec("6", "VOUT", "right", 0),
            PinSpec("5", "ST", "right", 1),
            PinSpec("4", "NC", "right", 2),
        ),
        width=15.24,
    )

    # SN65HVD230DR (SOIC-8)
    syms["SN65HVD230DR"] = SymbolSpec(
        "SN65HVD230DR",
        "U",
        "r2mote:SOIC-8",
        (
            PinSpec("1", "D_TXD", "left", 0),
            PinSpec("4", "R_RXD", "left", 1),
            PinSpec("8", "RS", "left", 2),
            PinSpec("2", "GND", "left", 3),
            PinSpec("3", "VCC_3V3", "right", 0),
            PinSpec("7", "CANH", "right", 1),
            PinSpec("6", "CANL", "right", 2),
            PinSpec("5", "VREF", "right", 3),
        ),
        width=17.78,
    )

    # PESD1CAN (SOT-23)
    syms["PESD1CAN"] = SymbolSpec(
        "PESD1CAN",
        "D",
        "r2mote:SOT-23",
        (
            PinSpec("1", "CANL", "left", 0),
            PinSpec("2", "CANH", "left", 1),
            PinSpec("3", "GND", "right", 0),
        ),
        width=12.70,
    )

    # PMOS_SOT23 (AO3401A / DMP4025L: 1=G, 2=S, 3=D)
    syms["PMOS_SOT23"] = SymbolSpec(
        "PMOS_SOT23",
        "Q",
        "r2mote:SOT-23",
        (
            PinSpec("1", "G", "left", 0),
            PinSpec("2", "S", "left", 1),
            PinSpec("3", "D", "right", 0),
        ),
        width=10.16,
    )

    # Diodes (Pin 1 = K, Pin 2 = A)
    for dsym, fp in (
        ("D_Schottky_SMA", "r2mote:D_SMA"),
        ("D_TVS_SMB", "r2mote:D_SMB"),
        ("D_Zener_SOD123", "r2mote:D_SOD-123"),
        ("D_Schottky_SOD323", "r2mote:D_SOD-323"),
        ("LED_0805", "r2mote:LED_0805"),
    ):
        syms[dsym] = SymbolSpec(
            dsym,
            "D",
            fp,
            (PinSpec("2", "A", "left", 0), PinSpec("1", "K", "right", 0)),
            width=7.62,
        )

    # 2-pin Passives
    for psym, pfx, fp in (
        ("R_0805", "R", "r2mote:R_0805"),
        ("C_0805", "C", "r2mote:C_0805"),
        ("C_1206", "C", "r2mote:C_1206"),
        ("Fuse_PPTC_0805", "F", "r2mote:Fuse_0805"),
        ("SW_Tact_6x6mm", "SW", "r2mote:SW_Tact_6x6mm"),
        ("BH_18650_1P", "BT", "r2mote:BH_18650_1P"),
        ("JST_PH_2_RA", "J", "r2mote:JST_PH_2_RA"),
    ):
        syms[psym] = SymbolSpec(
            psym,
            pfx,
            fp,
            (
                PinSpec("1", "+" if pfx in ("BT", "J") else "1", "left", 0),
                PinSpec("2", "-" if pfx in ("BT", "J") else "2", "right", 0),
            ),
            width=7.62,
        )

    # Slide Switch SS-12D00
    syms["SW_Slide_SS12D00"] = SymbolSpec(
        "SW_Slide_SS12D00",
        "SW",
        "r2mote:SW_Slide_SS12D00",
        (
            PinSpec("1", "1", "left", 0),
            PinSpec("2", "COM", "left", 1),
            PinSpec("3", "3", "right", 0),
        ),
        width=10.16,
    )

    # Generic 1xN connectors (N = 2, 3, 4, 8)
    for n in (2, 3, 4, 8):
        syms[f"Conn_01x0{n}"] = SymbolSpec(
            f"Conn_01x0{n}",
            "J",
            f"r2mote:PinHeader_1x0{n}_P2.54mm",
            tuple(PinSpec(str(i + 1), f"P{i + 1}", "left", i) for i in range(n)),
            width=10.16,
        )

    # TestPoint
    syms["TestPoint"] = SymbolSpec(
        "TestPoint",
        "TP",
        "r2mote:TestPoint_Pad_1.5mm",
        (PinSpec("1", "TP", "left", 0),),
        width=5.08,
        in_bom=False,
    )

    # MountingHole (0 pins)
    syms["MountingHole"] = SymbolSpec(
        "MountingHole",
        "H",
        "r2mote:MountingHole_3.2mm_M3",
        (),
        width=5.08,
        in_bom=False,
    )

    return syms


def render_lib_symbol(sym: SymbolSpec) -> str:
    """Render a KiCad 8 lib_symbol S-expression."""
    max_slot = max((p.index for p in sym.pins), default=0)
    half_w = sym.width / 2.0
    top_y = 2.54
    bot_y = -(max_slot * 2.54 + 2.54)
    in_bom = "yes" if sym.in_bom else "no"
    lines = [
        f'    (symbol "r2mote:{sym.name}" (pin_names (offset 1.016)) (exclude_from_sim no) (in_bom {in_bom}) (on_board yes)',
        f'      (property "Reference" "{sym.ref_prefix}" (at 0 {fmt(top_y + 1.5)} 0) (effects (font (size 1.27 1.27))))',
        f'      (property "Value" "{sym.name}" (at 0 {fmt(bot_y - 1.5)} 0) (effects (font (size 1.27 1.27))))',
        f'      (property "Footprint" "{sym.footprint}" (at 0 0 0) (effects (font (size 1.27 1.27)) (hide yes)))',
        f'      (property "Datasheet" "" (at 0 0 0) (effects (font (size 1.27 1.27)) (hide yes)))',
        f'      (symbol "{sym.name}_0_1"',
        f'        (rectangle (start {fmt(-half_w)} {fmt(top_y)}) (end {fmt(half_w)} {fmt(bot_y)}) (stroke (width 0.254) (type default)) (fill (type background))))',
        f'      (symbol "{sym.name}_1_1"',
    ]
    for p in sym.pins:
        ly = -p.index * 2.54
        if p.side == "left":
            lx = -(half_w + 2.54)
            ang = 0
        else:
            lx = half_w + 2.54
            ang = 180
        lines.append(
            f'        (pin passive line (at {fmt(lx)} {fmt(ly)} {ang}) (length 2.54)'
            f' (name "{p.name}" (effects (font (size 1.0 1.0))))'
            f' (number "{p.number}" (effects (font (size 1.0 1.0)))))'
        )
    lines.append("      ))")
    return "\n".join(lines)


def add_oriented_footprints_and_symbols(
    fps: Dict[str, FootprintSpec], syms: Dict[str, SymbolSpec]
) -> None:
    """Add 0-degree pre-oriented footprints so PCB placement uses angle=0 everywhere."""
    # Horizontal ESP32-DevKitC_38_H: USB port at Left (-X = -25.28), Antenna at Right (+X = +29.12)
    # Top row (X from +22.86 down to -22.86 at Y = -12.70): Left header J2 (Pin 1 at +22.86, Pin 19 at -22.86)
    # Wait: let's verify physical 3D rotation!
    # Unrotated (Antenna at Top -Y, USB at Bottom +Y, viewed from Top F.Cu):
    #   Left header J2 is at X = -12.70, Y = -22.86 (Pin 1) .. +22.86 (Pin 19 EXT_5V).
    #   Right header J3 is at X = +12.70, Y = -22.86 (Pin 38 GND) .. +22.86 (Pin 20 CLK).
    # Rotate 90 degrees CLOCKWISE when viewed from Top (so Bottom USB moves to Left -X, Top Antenna moves to Right +X):
    #   (x_new, y_new) = (-y_old, x_old) in Y-down screen coordinates!
    #   Check:
    #     Top Antenna (0, -29.12) -> (+29.12, 0) [Right!]
    #     Bottom USB  (0, +25.28) -> (-25.28, 0) [Left!]
    #     Left J2 Pin 1 (-12.70, -22.86) -> (+22.86, -12.70) [Top-Right!]
    #     Left J2 Pin 19 (-12.70, +22.86) -> (-22.86, -12.70) [Top-Left!]
    #     Right J3 Pin 38 (+12.70, -22.86) -> (+22.86, +12.70) [Bottom-Right!]
    #     Right J3 Pin 20 (+12.70, +22.86) -> (-22.86, +12.70) [Bottom-Left!]
    #   Verify 2D determinant in Y-down: det([[-0, -1], [1, 0]]) = +1 (pure rigid 3D top-side rotation, NO mirror!).
    esp_v = fps["ESP32_DevKitC_38"]
    esp_h_pads = tuple(
        PadSpec(p.number, p.pad_type, p.shape, -p.y, p.x, p.h, p.w, p.drill)
        for p in esp_v.pads
    )
    fps["ESP32_DevKitC_38_H"] = FootprintSpec(
        name="ESP32_DevKitC_38_H",
        attr="through_hole",
        pads=esp_h_pads,
        crtyd=(-25.00, -13.95, 28.80, 13.95),
        fab_rect=(-25.28, -13.95, 29.12, 13.95),
        silk_rect=(-24.40, -14.10, 24.20, 14.10),
        silk_texts=(
            ("USB", -23.0, 0.0, 0.9),
            ("ANTENNA KEEP CLEAR", 26.2, 0.0, 0.8),
            ("4MB WROOM-32 ONLY - NO WROVER / NO PSRAM", -1.0, -2.0, 0.85),
        ),
        ref_pos=(0.0, -15.0),
        val_pos=(0.0, 2.5),
    )
    syms["ESP32_DevKitC_38_H"] = SymbolSpec(
        "ESP32_DevKitC_38_H",
        "U",
        "r2mote:ESP32_DevKitC_38_H",
        syms["ESP32_DevKitC_38"].pins,
        width=30.48,
    )

    # Vertical ELRS_Module_1x04_V (14.0 x 22.0 mm, 90 deg CCW from horizontal: (x_new, y_new) = (y_old, -x_old))
    # Antenna at Top (-Y), 1x4 header at Bottom (+Y = +9.0)
    elrs_h = fps["ELRS_Module_1x04"]
    elrs_v_pads = tuple(
        PadSpec(p.number, p.pad_type, p.shape, p.y, -p.x, p.h, p.w, p.drill)
        for p in elrs_h.pads
    )
    fps["ELRS_Module_1x04_V"] = FootprintSpec(
        name="ELRS_Module_1x04_V",
        attr="through_hole",
        pads=elrs_v_pads,
        crtyd=(-7.0, -11.0, 7.0, 11.0),
        fab_rect=(-6.8, -10.8, 6.8, 10.8),
        silk_rect=(-6.8, -10.8, 6.8, 10.8),
        silk_texts=(
            ("ANT ^", 0.0, -6.5, 0.85),
            ("ELRS 2.4G", 0.0, -1.5, 0.85),
        ),
        ref_pos=(0.0, -12.0),
        val_pos=(0.0, 4.0),
    )
    syms["ELRS_Module_1x04_V"] = SymbolSpec(
        "ELRS_Module_1x04_V",
        "J",
        "r2mote:ELRS_Module_1x04_V",
        syms["ELRS_Module_1x04"].pins,
        width=17.78,
    )

    # Vertical 1x3 PWM header (Pin 1 GND at Bottom +2.54, Pin 2 V_PWM at 0, Pin 3 SIG at Top -2.54)
    fps["PinHeader_1x03_V_P2.54mm"] = FootprintSpec(
        name="PinHeader_1x03_V_P2.54mm",
        attr="through_hole",
        pads=(
            PadSpec("1", "thru_hole", "rect", 0.0, 2.54, 1.7, 1.7, 1.0),
            PadSpec("2", "thru_hole", "circle", 0.0, 0.0, 1.7, 1.7, 1.0),
            PadSpec("3", "thru_hole", "circle", 0.0, -2.54, 1.7, 1.7, 1.0),
        ),
        crtyd=(-1.30, -3.95, 1.30, 3.95),
        fab_rect=(-1.20, -3.81, 1.20, 3.81),
        silk_rect=(-1.22, -3.85, 1.22, 3.85),
        ref_pos=(0.0, -4.8),
        val_pos=(0.0, 4.8),
    )
    syms["Conn_01x03_V"] = SymbolSpec(
        "Conn_01x03_V",
        "J",
        "r2mote:PinHeader_1x03_V_P2.54mm",
        syms["Conn_01x03"].pins,
        width=10.16,
    )
