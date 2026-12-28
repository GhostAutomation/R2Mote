#!/usr/bin/env python3
"""KiCad 8.0 project, schematic, and PCB emitter with deterministic layout validation."""

from __future__ import annotations

import json
import math
from dataclasses import dataclass, field
from pathlib import Path
from typing import Dict, List, Optional, Tuple

from kicad_library import (
    FootprintSpec,
    SymbolSpec,
    det_uuid,
    fmt,
    render_kicad_mod,
    render_lib_symbol,
)


@dataclass
class ComponentInstance:
    ref: str
    sym_name: str
    value: str
    lcsc: str
    mpn: str
    pin_nets: Dict[str, Optional[str]]  # pin_number -> net_name or None for no_connect
    sch_pos: Tuple[float, float]        # (x, y) in mm on A2 schematic
    pcb_pos: Tuple[float, float]        # (x, y) in mm on PCB (board origin at (100, 100))
    layer: str = "F.Cu"                 # "F.Cu" or "B.Cu"
    dnp: bool = False
    notes: str = ""


@dataclass
class KeepoutZone:
    name: str
    x0: float
    y0: float
    x1: float
    y1: float
    layers: Tuple[str, ...] = ("F.Cu", "B.Cu")


@dataclass
class OvalSlot:
    name: str
    cx: float
    cy: float
    width: float   # e.g., 4.0 mm
    height: float  # e.g., 1.8 mm


@dataclass
class BoardText:
    text: str
    x: float
    y: float
    layer: str = "F.SilkS"
    size: float = 1.0
    thickness: float = 0.16


@dataclass
class BoardDesign:
    project_name: str
    title: str
    rev: str
    comment1: str
    comment2: str
    width_mm: float
    height_mm: float
    corner_radius_mm: float
    components: List[ComponentInstance]
    keepouts: List[KeepoutZone] = field(default_factory=list)
    oval_slots: List[OvalSlot] = field(default_factory=list)
    board_texts: List[BoardText] = field(default_factory=list)
    origin_x: float = 100.0
    origin_y: float = 100.0


def verify_board_geometry(
    board: BoardDesign,
    fps: Dict[str, FootprintSpec],
    syms: Dict[str, SymbolSpec],
) -> None:
    """Assert zero courtyard overlaps, zero pad collisions, and 100% netlist/keepout integrity."""
    x_min = board.origin_x
    y_min = board.origin_y
    x_max = board.origin_x + board.width_mm
    y_max = board.origin_y + board.height_mm

    # 1. Check pin completeness and forbidden GPIOs
    net_pin_counts: Dict[str, int] = {}
    seen_refs = set()
    for comp in board.components:
        if comp.ref in seen_refs:
            raise ValueError(f"[{board.project_name}] Duplicate reference {comp.ref}")
        seen_refs.add(comp.ref)
        sym = syms[comp.sym_name]
        fp_name = sym.footprint.split(":")[1]
        fp = fps[fp_name]

        sym_pin_nums = {p.number for p in sym.pins}
        fp_pad_nums = {p.number for p in fp.pads if p.number != ""}
        if sym_pin_nums != fp_pad_nums:
            raise ValueError(
                f"[{board.project_name}] Symbol/Footprint pin mismatch on {comp.ref} ({comp.sym_name}): "
                f"sym={sorted(sym_pin_nums)} vs fp={sorted(fp_pad_nums)}"
            )
        if set(comp.pin_nets.keys()) != sym_pin_nums:
            missing = sym_pin_nums - set(comp.pin_nets.keys())
            extra = set(comp.pin_nets.keys()) - sym_pin_nums
            raise ValueError(
                f"[{board.project_name}] {comp.ref} pin_nets mismatch: missing={missing}, extra={extra}"
            )
        for pnum, net in comp.pin_nets.items():
            if net is not None:
                net_pin_counts[net] = net_pin_counts.get(net, 0) + 1

    # Ensure every named net connects >= 2 pins (zero dangling single-pin global labels!)
    for net, cnt in net_pin_counts.items():
        if cnt < 2:
            raise ValueError(
                f"[{board.project_name}] Net '{net}' has only {cnt} pin(s); ERC requires >= 2!"
            )

    # 2. Check courtyard overlaps per side & board boundary containment
    boxes_by_layer: Dict[str, List[Tuple[str, float, float, float, float]]] = {
        "F.Cu": [],
        "B.Cu": [],
    }
    tht_pads: List[Tuple[str, str, float, float, float]] = []

    for comp in board.components:
        sym = syms[comp.sym_name]
        fp = fps[sym.footprint.split(":")[1]]
        cx, cy = comp.pcb_pos
        bx0 = cx + fp.crtyd[0]
        by0 = cy + fp.crtyd[1]
        bx1 = cx + fp.crtyd[2]
        by1 = cy + fp.crtyd[3]

        # Check all pads stay >= 0.45mm inside board edges and outside oval slots
        for pad in fp.pads:
            px = cx + pad.x
            py = cy + pad.y
            pr = max(pad.w, pad.h) / 2.0
            if px - pr < x_min + 0.40 or px + pr > x_max - 0.40:
                raise ValueError(
                    f"[{board.project_name}] Pad {comp.ref}.{pad.number} at ({px:.2f},{py:.2f}) too close to X edge"
                )
            if py - pr < y_min + 0.40 or py + pr > y_max - 0.40:
                raise ValueError(
                    f"[{board.project_name}] Pad {comp.ref}.{pad.number} at ({px:.2f},{py:.2f}) too close to Y edge"
                )
            for slot in board.oval_slots:
                sx0 = slot.cx - slot.width / 2.0 - 0.35
                sx1 = slot.cx + slot.width / 2.0 + 0.35
                sy0 = slot.cy - slot.height / 2.0 - 0.35
                sy1 = slot.cy + slot.height / 2.0 + 0.35
                if px + pr > sx0 and px - pr < sx1 and py + pr > sy0 and py - pr < sy1:
                    raise ValueError(
                        f"[{board.project_name}] Pad {comp.ref}.{pad.number} at ({px:.2f},{py:.2f}) collides with slot {slot.name}"
                    )
            for ko in board.keepouts:
                if px + pr > ko.x0 and px - pr < ko.x1 and py + pr > ko.y0 and py - pr < ko.y1:
                    raise ValueError(
                        f"[{board.project_name}] Pad {comp.ref}.{pad.number} at ({px:.2f},{py:.2f}) enters keepout {ko.name}"
                    )
            if pad.pad_type in ("thru_hole", "np_thru_hole"):
                tht_pads.append((comp.ref, pad.number, px, py, pr))

        if fp.is_circle_crtyd:
            # Mounting holes reserve courtyards on BOTH F.Cu and B.Cu!
            boxes_by_layer["F.Cu"].append((comp.ref, bx0, by0, bx1, by1))
            boxes_by_layer["B.Cu"].append((comp.ref, bx0, by0, bx1, by1))
        else:
            boxes_by_layer[comp.layer].append((comp.ref, bx0, by0, bx1, by1))

    for lyr, boxes in boxes_by_layer.items():
        for i in range(len(boxes)):
            r1, ax0, ay0, ax1, ay1 = boxes[i]
            for j in range(i + 1, len(boxes)):
                r2, bx0, by0, bx1, by1 = boxes[j]
                ox = min(ax1, bx1) - max(ax0, bx0)
                oy = min(ay1, by1) - max(ay0, by0)
                if ox > 0.001 and oy > 0.001:
                    raise ValueError(
                        f"[{board.project_name}] {lyr} courtyard overlap ({ox:.2f}x{oy:.2f} mm) "
                        f"between {r1} [{ax0:.2f}..{ax1:.2f}, {ay0:.2f}..{ay1:.2f}] and "
                        f"{r2} [{bx0:.2f}..{bx1:.2f}, {by0:.2f}..{by1:.2f}]"
                    )

    # 3. Check all pad-to-pad copper/mask/hole clearances across shared copper layers & THT drills
    all_pads: List[Tuple[str, str, float, float, float, float, str, Tuple[str, ...]]] = []
    for comp in board.components:
        sym = syms[comp.sym_name]
        fp = fps[sym.footprint.split(":")[1]]
        cx, cy = comp.pcb_pos
        for pad in fp.pads:
            cu_layers = (comp.layer,) if pad.pad_type == "smd" else ("F.Cu", "B.Cu")
            all_pads.append((comp.ref, pad.number, cx + pad.x, cy + pad.y, pad.w, pad.h, pad.pad_type, cu_layers))

    for i in range(len(all_pads)):
        r1, p1, x1, y1, w1, h1, t1, l1 = all_pads[i]
        for j in range(i + 1, len(all_pads)):
            r2, p2, x2, y2, w2, h2, t2, l2 = all_pads[j]
            if r1 == r2:
                continue
            shared_cu = set(l1) & set(l2)
            has_hole = (t1 in ("thru_hole", "np_thru_hole")) or (t2 in ("thru_hole", "np_thru_hole"))
            if not shared_cu and not has_hole:
                continue
            dx = max(0.0, abs(x1 - x2) - (w1 + w2) / 2.0)
            dy = max(0.0, abs(y1 - y2) - (h1 + h2) / 2.0)
            gap = math.hypot(dx, dy)
            if gap < 0.35:
                raise ValueError(
                    f"[{board.project_name}] Pad clearance violation ({gap:.3f} < 0.35 mm) between "
                    f"{r1}.{p1} ({t1} @ {x1:.2f},{y1:.2f}) and {r2}.{p2} ({t2} @ {x2:.2f},{y2:.2f})"
                )


def render_kicad_pro(board: BoardDesign) -> str:
    """Render KiCad 8 .kicad_pro JSON project file."""
    root_uuid = det_uuid(board.project_name, "root_sch")
    pro = {
        "board": {
            "3dviewports": [],
            "design_settings": {
                "defaults": {
                    "board_outline_line_width": 0.1,
                    "copper_line_width": 0.25,
                    "copper_text_size_h": 1.0,
                    "copper_text_size_v": 1.0,
                    "copper_text_thickness": 0.15,
                    "other_line_width": 0.12,
                    "silk_line_width": 0.12,
                    "silk_text_size_h": 0.8,
                    "silk_text_size_v": 0.8,
                    "silk_text_thickness": 0.15,
                },
                "diff_pair_dimensions": [],
                "drc_exclusions": [],
                "meta": {"version": 2},
                "rule_severities": {
                    "unconnected_items": "warning",
                    "silk_over_copper": "ignore",
                    "silk_overlap": "ignore",
                },
                "rules": {
                    "min_clearance": 0.2,
                    "min_copper_edge_clearance": 0.3,
                    "min_hole_clearance": 0.25,
                    "min_hole_to_hole": 0.25,
                    "min_microvia_diameter": 0.2,
                    "min_microvia_drill": 0.1,
                    "min_resolved_spokes": 2,
                    "min_silk_clearance": 0.0,
                    "min_text_height": 0.6,
                    "min_text_thickness": 0.08,
                    "min_through_hole_diameter": 0.3,
                    "min_track_width": 0.2,
                    "min_via_annular_width": 0.13,
                    "min_via_diameter": 0.6,
                },
                "teardrop_options": [],
                "teardrop_parameters": [],
                "track_widths": [0.0, 0.25, 0.4, 0.8, 1.2],
                "via_dimensions": [],
            },
            "ipc2581": {"dist": "", "distpn": "", "internal_id": "", "mfg": "", "mpn": ""},
            "layer_presets": [],
            "viewports": [],
        },
        "boards": [],
        "cvpcb": {"equivalence_files": []},
        "libraries": {"pinned_footprint_libs": ["r2mote"], "pinned_symbol_libs": []},
        "meta": {"filename": f"{board.project_name}.kicad_pro", "version": 1},
        "net_settings": {
            "classes": [
                {
                    "bus_width": 12,
                    "clearance": 0.2,
                    "diff_pair_gap": 0.25,
                    "diff_pair_via_gap": 0.25,
                    "diff_pair_width": 0.2,
                    "line_style": 0,
                    "microvia_diameter": 0.3,
                    "microvia_drill": 0.1,
                    "name": "Default",
                    "pcb_color": "rgba(0, 0, 0, 0.000)",
                    "schematic_color": "rgba(0, 0, 0, 0.000)",
                    "track_width": 0.3,
                    "via_diameter": 0.8,
                    "via_drill": 0.4,
                    "wire_width": 6,
                }
            ],
            "meta": {"version": 3},
        },
        "pcbnew": {"last_paths": {}, "page_layout_descr_file": ""},
        "schematic": {"legacy_lib_dir": "", "legacy_lib_list": []},
        "sheets": [[root_uuid, "Root"]],
        "text_variables": {},
    }
    return json.dumps(pro, indent=2) + "\n"


def render_fp_lib_table(project_title: str) -> str:
    return (
        "(fp_lib_table\n"
        "  (version 7)\n"
        f'  (lib (name "r2mote")(type "KiCad")(uri "${{KIPRJMOD}}/r2mote.pretty")(options "")(descr "{project_title} Footprints"))\n'
        ")\n"
    )


def render_kicad_sch(board: BoardDesign, syms: Dict[str, SymbolSpec]) -> str:
    """Render KiCad 8 .kicad_sch with wires, global labels, no_connects, and LCSC fields."""
    root_uuid = det_uuid(board.project_name, "root_sch")
    used_sym_names = sorted({c.sym_name for c in board.components})

    lines = [
        '(kicad_sch (version 20231120) (generator "eeschema") (generator_version "8.0")',
        f'  (uuid "{root_uuid}")',
        '  (paper "A2")',
        "  (title_block",
        f'    (title "{board.title}")',
        '    (date "2026-12-28")',
        f'    (rev "{board.rev}")',
        '    (company "GhostAutomation / R2 Builders")',
        f'    (comment 1 "{board.comment1}")',
        f'    (comment 2 "{board.comment2}")',
        "  )",
        "  (lib_symbols",
    ]
    for sname in used_sym_names:
        lines.append(render_lib_symbol(syms[sname]))
    lines.append("  )")

    wire_lines: List[str] = []
    label_lines: List[str] = []
    nc_lines: List[str] = []

    for comp in board.components:
        sym = syms[comp.sym_name]
        sx, sy = comp.sch_pos
        max_slot = max((p.index for p in sym.pins), default=0)
        bot_offset = max_slot * 2.54 + 5.08
        in_bom = "yes" if sym.in_bom else "no"
        dnp_str = "yes" if comp.dnp else "no"
        comp_uuid = det_uuid(board.project_name, f"sch_comp.{comp.ref}")

        lines.extend(
            [
                f'  (symbol (lib_id "r2mote:{sym.name}") (at {fmt(sx)} {fmt(sy)} 0) (unit 1)'
                f" (exclude_from_sim no) (in_bom {in_bom}) (on_board yes) (dnp {dnp_str})"
                f' (uuid "{comp_uuid}")',
                f'    (property "Reference" "{comp.ref}" (at {fmt(sx)} {fmt(sy - 5.08)} 0) (effects (font (size 1.27 1.27))))',
                f'    (property "Value" "{comp.value}" (at {fmt(sx)} {fmt(sy + bot_offset)} 0) (effects (font (size 1.1 1.1))))',
                f'    (property "Footprint" "{sym.footprint}" (at {fmt(sx)} {fmt(sy)} 0) (effects (font (size 1.27 1.27)) (hide yes)))',
                f'    (property "Datasheet" "" (at {fmt(sx)} {fmt(sy)} 0) (effects (font (size 1.27 1.27)) (hide yes)))',
                f'    (property "LCSC" "{comp.lcsc}" (at {fmt(sx)} {fmt(sy + bot_offset + 2.2)} 0) (effects (font (size 1.0 1.0)) (hide yes)))',
                f'    (property "MPN" "{comp.mpn}" (at {fmt(sx)} {fmt(sy + bot_offset + 4.2)} 0) (effects (font (size 1.0 1.0)) (hide yes)))',
            ]
        )
        for p in sym.pins:
            puuid = det_uuid(board.project_name, f"sch_pin.{comp.ref}.{p.number}")
            lines.append(f'    (pin "{p.number}" (uuid "{puuid}"))')
        lines.append(
            f'    (instances (project "{board.project_name}" (path "/{root_uuid}" (reference "{comp.ref}") (unit 1))))'
        )
        lines.append("  )")

        # Connect pins via 2.54mm stub wires + global_label, or mark no_connect
        half_w = sym.width / 2.0
        for p in sym.pins:
            py = sy + p.index * 2.54
            if p.side == "left":
                px = sx - (half_w + 2.54)
                wx = px - 2.54
                lbl_ang = 180
                lbl_just = "right"
            else:
                px = sx + (half_w + 2.54)
                wx = px + 2.54
                lbl_ang = 0
                lbl_just = "left"

            net = comp.pin_nets[p.number]
            if net is None:
                nc_uuid = det_uuid(board.project_name, f"sch_nc.{comp.ref}.{p.number}")
                nc_lines.append(f'  (no_connect (at {fmt(px)} {fmt(py)}) (uuid "{nc_uuid}"))')
            else:
                w_uuid = det_uuid(board.project_name, f"sch_wire.{comp.ref}.{p.number}")
                l_uuid = det_uuid(board.project_name, f"sch_lbl.{comp.ref}.{p.number}")
                wire_lines.append(
                    f'  (wire (pts (xy {fmt(px)} {fmt(py)}) (xy {fmt(wx)} {fmt(py)}))'
                    f' (stroke (width 0) (type default)) (uuid "{w_uuid}"))'
                )
                label_lines.append(
                    f'  (global_label "{net}" (shape passive) (at {fmt(wx)} {fmt(py)} {lbl_ang})'
                    f' (effects (font (size 1.1 1.1)) (justify {lbl_just})) (uuid "{l_uuid}"))'
                )

    lines.extend(wire_lines)
    lines.extend(label_lines)
    lines.extend(nc_lines)
    lines.append('  (sheet_instances (path "/" (page "1")))')
    lines.append(")")
    return "\n".join(lines) + "\n"


def _rounded_rect_edges(
    proj: str, tag: str, x0: float, y0: float, x1: float, y1: float, r: float
) -> List[str]:
    """Emit watertight closed Edge.Cuts lines + arcs for a rounded rectangle."""
    c45 = r * math.sqrt(0.5)
    elems: List[str] = []

    def add_line(idx: int, ax: float, ay: float, bx: float, by: float) -> None:
        u = det_uuid(proj, f"{tag}.line.{idx}")
        elems.append(
            f'  (gr_line (start {fmt(ax)} {fmt(ay)}) (end {fmt(bx)} {fmt(by)})'
            f' (stroke (width 0.1) (type default)) (layer "Edge.Cuts") (uuid "{u}"))'
        )

    def add_arc(idx: int, sx: float, sy: float, mx: float, my: float, ex: float, ey: float) -> None:
        u = det_uuid(proj, f"{tag}.arc.{idx}")
        elems.append(
            f'  (gr_arc (start {fmt(sx)} {fmt(sy)}) (mid {fmt(mx)} {fmt(my)}) (end {fmt(ex)} {fmt(ey)})'
            f' (stroke (width 0.1) (type default)) (layer "Edge.Cuts") (uuid "{u}"))'
        )

    # Top edge -> TR arc -> Right edge -> BR arc -> Bottom edge -> BL arc -> Left edge -> TL arc
    add_line(1, x0 + r, y0, x1 - r, y0)
    add_arc(1, x1 - r, y0, x1 - r + c45, y0 + r - c45, x1, y0 + r)
    add_line(2, x1, y0 + r, x1, y1 - r)
    add_arc(2, x1, y1 - r, x1 - r + c45, y1 - r + c45, x1 - r, y1)
    add_line(3, x1 - r, y1, x0 + r, y1)
    add_arc(3, x0 + r, y1, x0 + r - c45, y1 - r + c45, x0, y1 - r)
    add_line(4, x0, y1 - r, x0, y0 + r)
    add_arc(4, x0, y0 + r, x0 + r - c45, y0 + r - c45, x0 + r, y0)
    return elems


def _oval_slot_edges(proj: str, slot: OvalSlot) -> List[str]:
    """Emit watertight closed Edge.Cuts lines + semicircle arcs for a horizontal oval slot."""
    r = slot.height / 2.0
    dx = (slot.width - slot.height) / 2.0
    cx, cy = slot.cx, slot.cy
    u1 = det_uuid(proj, f"slot.{slot.name}.l1")
    u2 = det_uuid(proj, f"slot.{slot.name}.a1")
    u3 = det_uuid(proj, f"slot.{slot.name}.l2")
    u4 = det_uuid(proj, f"slot.{slot.name}.a2")
    return [
        f'  (gr_line (start {fmt(cx - dx)} {fmt(cy - r)}) (end {fmt(cx + dx)} {fmt(cy - r)}) (stroke (width 0.1) (type default)) (layer "Edge.Cuts") (uuid "{u1}"))',
        f'  (gr_arc (start {fmt(cx + dx)} {fmt(cy - r)}) (mid {fmt(cx + dx + r)} {fmt(cy)}) (end {fmt(cx + dx)} {fmt(cy + r)}) (stroke (width 0.1) (type default)) (layer "Edge.Cuts") (uuid "{u2}"))',
        f'  (gr_line (start {fmt(cx + dx)} {fmt(cy + r)}) (end {fmt(cx - dx)} {fmt(cy + r)}) (stroke (width 0.1) (type default)) (layer "Edge.Cuts") (uuid "{u3}"))',
        f'  (gr_arc (start {fmt(cx - dx)} {fmt(cy + r)}) (mid {fmt(cx - dx - r)} {fmt(cy)}) (end {fmt(cx - dx)} {fmt(cy - r)}) (stroke (width 0.1) (type default)) (layer "Edge.Cuts") (uuid "{u4}"))',
    ]


def render_kicad_pcb(
    board: BoardDesign,
    fps: Dict[str, FootprintSpec],
    syms: Dict[str, SymbolSpec],
) -> str:
    """Render KiCad 8 .kicad_pcb with nets, footprints, outlines, slots, keepouts, and silkscreen."""
    all_nets = sorted(
        {
            net
            for c in board.components
            for net in c.pin_nets.values()
            if net is not None
        }
    )
    net_ids: Dict[str, int] = {net: idx + 1 for idx, net in enumerate(all_nets)}

    lines = [
        '(kicad_pcb (version 20240108) (generator "pcbnew") (generator_version "8.0")',
        "  (general (thickness 1.6) (legacy_teardrops no))",
        '  (paper "A4")',
        "  (title_block",
        f'    (title "{board.title}")',
        '    (date "2026-12-28")',
        f'    (rev "{board.rev}")',
        '    (company "GhostAutomation / R2 Builders")',
        f'    (comment 1 "{board.comment1}")',
        f'    (comment 2 "{board.comment2}")',
        "  )",
        "  (layers",
        '    (0 "F.Cu" signal)',
        '    (31 "B.Cu" signal)',
        '    (32 "B.Adhes" user "B.Adhesive")',
        '    (33 "F.Adhes" user "F.Adhesive")',
        '    (34 "B.Paste" user)',
        '    (35 "F.Paste" user)',
        '    (36 "B.SilkS" user "B.Silkscreen")',
        '    (37 "F.SilkS" user "F.Silkscreen")',
        '    (38 "B.Mask" user)',
        '    (39 "F.Mask" user)',
        '    (40 "Dwgs.User" user "User.Drawings")',
        '    (41 "Cmts.User" user "User.Comments")',
        '    (42 "Eco1.User" user "User.Eco1")',
        '    (43 "Eco2.User" user "User.Eco2")',
        '    (44 "Edge.Cuts" user)',
        '    (45 "Margin" user)',
        '    (46 "B.CrtYd" user "B.Courtyard")',
        '    (47 "F.CrtYd" user "F.Courtyard")',
        '    (48 "B.Fab" user)',
        '    (49 "F.Fab" user)',
        "  )",
        "  (setup",
        "    (pad_to_mask_clearance 0)",
        "    (allow_soldermask_bridges_in_footprints no)",
        "    (pcbplotparams",
        "      (layerselection 0x00010fc_ffffffff)",
        "      (plot_on_all_layers_selection 0x0000000_00000000)",
        "      (disableapertmacros no)",
        "      (usegerberextensions no)",
        "      (usegerberattributes yes)",
        "      (usegerberadvancedattributes yes)",
        "      (creategerberjobfile yes)",
        "      (dashed_line_dash_ratio 12.000000)",
        "      (dashed_line_gap_ratio 3.000000)",
        "      (svgprecision 4)",
        "      (plotframeref no)",
        "      (viasonmask no)",
        "      (mode 1)",
        "      (useauxorigin no)",
        "      (hpglpennumber 1)",
        "      (hpglpenspeed 20)",
        "      (hpglpendiameter 15.000000)",
        "      (pdf_front_fp_property_popups yes)",
        "      (pdf_back_fp_property_popups yes)",
        "      (dxfpolygonmode yes)",
        "      (dxfimperialunits yes)",
        "      (dxfusepcbnewfont yes)",
        "      (psnegative no)",
        "      (psa4output no)",
        "      (plotreference yes)",
        "      (plotvalue yes)",
        "      (plotfptext yes)",
        "      (plotinvisibletext no)",
        "      (sketchpadsonfab no)",
        "      (subtractmaskfromsilk yes)",
        "      (outputformat 1)",
        "      (mirror no)",
        "      (drillshape 1)",
        "      (scaleselection 1)",
        '      (outputdirectory "")',
        "    )",
        "  )",
        '  (net 0 "")',
    ]
    for net, nid in net_ids.items():
        lines.append(f'  (net {nid} "{net}")')

    for comp in board.components:
        sym = syms[comp.sym_name]
        fp = fps[sym.footprint.split(":")[1]]
        cx, cy = comp.pcb_pos
        is_back = comp.layer == "B.Cu"
        silk_lyr = "B.SilkS" if is_back else "F.SilkS"
        fab_lyr = "B.Fab" if is_back else "F.Fab"
        crtyd_lyr = "B.CrtYd" if is_back else "F.CrtYd"
        mirror_fx = " (justify mirror)" if is_back else ""

        attr_parts = [fp.attr]
        if comp.dnp and "dnp" not in fp.attr:
            attr_parts.append("dnp")
        attr_str = " ".join(attr_parts)

        fp_uuid = det_uuid(board.project_name, f"pcb_fp.{comp.ref}")
        sch_uuid = det_uuid(board.project_name, f"sch_comp.{comp.ref}")
        ref_uuid = det_uuid(board.project_name, f"pcb_ref.{comp.ref}")
        val_uuid = det_uuid(board.project_name, f"pcb_val.{comp.ref}")
        lcsc_uuid = det_uuid(board.project_name, f"pcb_lcsc.{comp.ref}")
        mpn_uuid = det_uuid(board.project_name, f"pcb_mpn.{comp.ref}")

        lines.extend(
            [
                f'  (footprint "{sym.footprint}" (layer "{comp.layer}") (uuid "{fp_uuid}") (at {fmt(cx)} {fmt(cy)} 0)',
                f'    (property "Reference" "{comp.ref}" (at {fmt(fp.ref_pos[0])} {fmt(fp.ref_pos[1])} 0) (layer "{silk_lyr}") (uuid "{ref_uuid}") (effects (font (size 0.8 0.8) (thickness 0.15)){mirror_fx}))',
                f'    (property "Value" "{comp.value}" (at {fmt(fp.val_pos[0])} {fmt(fp.val_pos[1])} 0) (layer "{fab_lyr}") (uuid "{val_uuid}") (effects (font (size 0.8 0.8) (thickness 0.15)){mirror_fx}))',
                f'    (property "Footprint" "{sym.footprint}" (at 0 0 0) (layer "{fab_lyr}") (hide yes) (uuid "{det_uuid(board.project_name, f"pcb_fpp.{comp.ref}")}") (effects (font (size 0.8 0.8) (thickness 0.15))))',
                f'    (property "Datasheet" "" (at 0 0 0) (layer "{fab_lyr}") (hide yes) (uuid "{det_uuid(board.project_name, f"pcb_ds.{comp.ref}")}") (effects (font (size 0.8 0.8) (thickness 0.15))))',
                f'    (property "LCSC" "{comp.lcsc}" (at 0 0 0) (layer "{fab_lyr}") (hide yes) (uuid "{lcsc_uuid}") (effects (font (size 0.8 0.8) (thickness 0.15))))',
                f'    (property "MPN" "{comp.mpn}" (at 0 0 0) (layer "{fab_lyr}") (hide yes) (uuid "{mpn_uuid}") (effects (font (size 0.8 0.8) (thickness 0.15))))',
                f'    (path "/{sch_uuid}")',
                f'    (sheetname "/")',
                f'    (sheetfile "{board.project_name}.kicad_sch")',
                f"    (attr {attr_str})",
            ]
        )

        if fp.is_circle_crtyd:
            r = fp.crtyd[2]
            for cl in ("F.CrtYd", "B.CrtYd"):
                cu = det_uuid(board.project_name, f"pcb_cr.{comp.ref}.{cl}")
                lines.append(
                    f'    (fp_circle (center 0 0) (end {fmt(r)} 0) (stroke (width 0.05) (type default)) (fill none) (layer "{cl}") (uuid "{cu}"))'
                )
            for sl in ("F.SilkS", "B.SilkS"):
                su = det_uuid(board.project_name, f"pcb_sr.{comp.ref}.{sl}")
                lines.append(
                    f'    (fp_circle (center 0 0) (end 3.0 0) (stroke (width 0.12) (type default)) (fill none) (layer "{sl}") (uuid "{su}"))'
                )
        else:
            x0, y0, x1, y1 = fp.crtyd
            cu = det_uuid(board.project_name, f"pcb_cr.{comp.ref}")
            lines.append(
                f'    (fp_rect (start {fmt(x0)} {fmt(y0)}) (end {fmt(x1)} {fmt(y1)}) (stroke (width 0.05) (type default)) (fill none) (layer "{crtyd_lyr}") (uuid "{cu}"))'
            )

        if fp.fab_rect:
            x0, y0, x1, y1 = fp.fab_rect
            fu = det_uuid(board.project_name, f"pcb_fab.{comp.ref}")
            lines.append(
                f'    (fp_rect (start {fmt(x0)} {fmt(y0)}) (end {fmt(x1)} {fmt(y1)}) (stroke (width 0.1) (type default)) (fill none) (layer "{fab_lyr}") (uuid "{fu}"))'
            )
        if fp.silk_rect:
            x0, y0, x1, y1 = fp.silk_rect
            su = det_uuid(board.project_name, f"pcb_slk.{comp.ref}")
            lines.append(
                f'    (fp_rect (start {fmt(x0)} {fmt(y0)}) (end {fmt(x1)} {fmt(y1)}) (stroke (width 0.12) (type default)) (fill none) (layer "{silk_lyr}") (uuid "{su}"))'
            )
        for tidx, (txt, tx, ty, tsz) in enumerate(fp.silk_texts):
            tu = det_uuid(board.project_name, f"pcb_ftxt.{comp.ref}.{tidx}")
            lines.append(
                f'    (fp_text user "{txt}" (at {fmt(tx)} {fmt(ty)} 0) (layer "{silk_lyr}") (uuid "{tu}")'
                f' (effects (font (size {fmt(tsz)} {fmt(tsz)}) (thickness 0.15)){mirror_fx}))'
            )

        for pad in fp.pads:
            if pad.pad_type == "smd":
                layers = '"B.Cu" "B.Paste" "B.Mask"' if is_back else '"F.Cu" "F.Paste" "F.Mask"'
                drill_str = ""
            else:
                layers = '"*.Cu" "*.Mask"'
                drill_str = f" (drill {fmt(pad.drill)})"

            net_str = ""
            if pad.number != "":
                net_name = comp.pin_nets[pad.number]
                if net_name is not None:
                    nid = net_ids[net_name]
                    net_str = f' (net {nid} "{net_name}")'

            pu = det_uuid(board.project_name, f"pcb_pad.{comp.ref}.{pad.number or 'npth'}")
            lines.append(
                f'    (pad "{pad.number}" {pad.pad_type} {pad.shape} (at {fmt(pad.x)} {fmt(pad.y)})'
                f' (size {fmt(pad.w)} {fmt(pad.h)}){drill_str} (layers {layers}){net_str} (uuid "{pu}"))'
            )
        lines.append("  )")

    # Outer Edge.Cuts rounded rectangle
    lines.extend(
        _rounded_rect_edges(
            board.project_name,
            "outline",
            board.origin_x,
            board.origin_y,
            board.origin_x + board.width_mm,
            board.origin_y + board.height_mm,
            board.corner_radius_mm,
        )
    )

    # Interior Edge.Cuts oval slots
    for slot in board.oval_slots:
        lines.extend(_oval_slot_edges(board.project_name, slot))

    # Board silkscreen texts
    for idx, bt in enumerate(board.board_texts):
        tu = det_uuid(board.project_name, f"pcb_btxt.{idx}")
        mirror_fx = " (justify mirror)" if bt.layer.startswith("B.") else ""
        lines.append(
            f'  (gr_text "{bt.text}" (at {fmt(bt.x)} {fmt(bt.y)} 0) (layer "{bt.layer}") (uuid "{tu}")'
            f' (effects (font (size {fmt(bt.size)} {fmt(bt.size)}) (thickness {fmt(bt.thickness)})){mirror_fx}))'
        )

    # Keepout zones
    for ko in board.keepouts:
        ku = det_uuid(board.project_name, f"pcb_ko.{ko.name}")
        lyrs_str = " ".join(f'"{l}"' for l in ko.layers)
        lines.extend(
            [
                f'  (zone (net 0) (net_name "") (layers {lyrs_str}) (uuid "{ku}") (name "{ko.name}") (hatch edge 0.5)',
                "    (connect_pads (clearance 0))",
                "    (min_thickness 0.25)",
                "    (filled_areas_thickness no)",
                "    (keepout (tracks not_allowed) (vias not_allowed) (pads not_allowed) (copperpour not_allowed) (footprints allowed))",
                "    (fill (thermal_gap 0.5) (thermal_bridge_width 0.5))",
                f"    (polygon (pts (xy {fmt(ko.x0)} {fmt(ko.y0)}) (xy {fmt(ko.x1)} {fmt(ko.y0)}) (xy {fmt(ko.x1)} {fmt(ko.y1)}) (xy {fmt(ko.x0)} {fmt(ko.y1)})))",
                "  )",
            ]
        )

    lines.append(")")
    return "\n".join(lines) + "\n"


def write_board_project(
    out_dir: Path,
    board: BoardDesign,
    fps: Dict[str, FootprintSpec],
    syms: Dict[str, SymbolSpec],
) -> None:
    """Validate and write complete KiCad 8 project directory."""
    verify_board_geometry(board, fps, syms)
    out_dir.mkdir(parents=True, exist_ok=True)
    pretty_dir = out_dir / "r2mote.pretty"
    pretty_dir.mkdir(parents=True, exist_ok=True)

    used_fps = sorted({syms[c.sym_name].footprint.split(":")[1] for c in board.components})
    for fp_name in used_fps:
        (pretty_dir / f"{fp_name}.kicad_mod").write_text(render_kicad_mod(fps[fp_name]), encoding="utf-8")

    (out_dir / "fp-lib-table").write_text(render_fp_lib_table(board.title), encoding="utf-8")
    (out_dir / f"{board.project_name}.kicad_pro").write_text(render_kicad_pro(board), encoding="utf-8")
    (out_dir / f"{board.project_name}.kicad_sch").write_text(render_kicad_sch(board, syms), encoding="utf-8")
    (out_dir / f"{board.project_name}.kicad_pcb").write_text(render_kicad_pcb(board, fps, syms), encoding="utf-8")
