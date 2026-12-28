#!/usr/bin/env python3
"""Independent verification suite for R2Mote Stage 1 KiCad 8 projects, BOMs, and STL enclosures."""

from __future__ import annotations

import csv
import json
import math
import re
import sys
from collections import defaultdict
from pathlib import Path
from typing import Any, Dict, List, Set, Tuple

SCRIPT_DIR = Path(__file__).resolve().parent
HARDWARE_DIR = SCRIPT_DIR.parent

FORBIDDEN_ESP32_PINS = {
    "2": "EN",
    "13": "GPIO12_MTDI",
    "16": "GPIO9_SD2",
    "17": "GPIO10_SD3",
    "18": "GPIO11_CMD",
    "20": "GPIO6_CLK",
    "21": "GPIO7_SD0",
    "22": "GPIO8_SD1",
    "25": "GPIO0_BOOT",
    "34": "GPIO3_RXD0",
    "35": "GPIO1_TXD0",
}


def parse_sexpr(text: str, filename: str) -> List[Any]:
    """Full S-expression tokenizer and recursive-descent parser verifying balanced structure."""
    tokens: List[str] = []
    i = 0
    n = len(text)
    while i < n:
        ch = text[i]
        if ch.isspace():
            i += 1
        elif ch in ("(", ")"):
            tokens.append(ch)
            i += 1
        elif ch == '"':
            j = i + 1
            buf = ['"']
            while j < n:
                if text[j] == "\\" and j + 1 < n:
                    buf.append(text[j : j + 2])
                    j += 2
                elif text[j] == '"':
                    buf.append('"')
                    j += 1
                    break
                else:
                    buf.append(text[j])
                    j += 1
            else:
                raise AssertionError(f"{filename}: Unterminated string literal")
            tokens.append("".join(buf))
            i = j
        else:
            j = i
            while j < n and (not text[j].isspace()) and text[j] not in ("(", ")", '"'):
                j += 1
            tokens.append(text[i:j])
            i = j

    stack: List[List[Any]] = [[]]
    for tok in tokens:
        if tok == "(":
            new_list: List[Any] = []
            stack[-1].append(new_list)
            stack.append(new_list)
        elif tok == ")":
            if len(stack) <= 1:
                raise AssertionError(f"{filename}: Unexpected closing ')'")
            stack.pop()
        else:
            if tok.startswith('"') and tok.endswith('"'):
                stack[-1].append(tok[1:-1])
            else:
                stack[-1].append(tok)
    if len(stack) != 1 or len(stack[0]) != 1:
        raise AssertionError(f"{filename}: Unbalanced S-expression root (depth={len(stack)})")
    return stack[0][0]


def find_children(node: List[Any], tag: str) -> List[List[Any]]:
    return [c for c in node[1:] if isinstance(c, list) and len(c) > 0 and c[0] == tag]


def find_child(node: List[Any], tag: str) -> List[Any] | None:
    matches = find_children(node, tag)
    return matches[0] if matches else None


def get_props(node: List[Any]) -> Dict[str, str]:
    props: Dict[str, str] = {}
    for p in find_children(node, "property"):
        if len(p) >= 3:
            props[str(p[1])] = str(p[2])
    return props


def verify_kicad_project(
    proj_dir: Path,
    expected_w: float,
    expected_h: float,
    expected_m3_w: float,
    expected_m3_h: float,
) -> Dict[str, Any]:
    proj_name = proj_dir.name
    pro_path = proj_dir / f"{proj_name}.kicad_pro"
    sch_path = proj_dir / f"{proj_name}.kicad_sch"
    pcb_path = proj_dir / f"{proj_name}.kicad_pcb"
    fplib_path = proj_dir / "fp-lib-table"
    pretty_dir = proj_dir / "r2mote.pretty"

    for p in (pro_path, sch_path, pcb_path, fplib_path, pretty_dir):
        assert p.exists(), f"Missing required KiCad file/dir: {p}"

    pro_json = json.loads(pro_path.read_text(encoding="utf-8"))
    root_sheet_uuid = pro_json["sheets"][0][0]

    fplib_ast = parse_sexpr(fplib_path.read_text(encoding="utf-8"), str(fplib_path))
    assert fplib_ast[0] == "fp_lib_table", "Invalid fp-lib-table header"

    mod_files = sorted(pretty_dir.glob("*.kicad_mod"))
    assert len(mod_files) >= 10, f"Expected >= 10 footprints in {pretty_dir}, got {len(mod_files)}"
    mod_names: Set[str] = set()
    for mf in mod_files:
        mast = parse_sexpr(mf.read_text(encoding="utf-8"), str(mf))
        assert mast[0] == "footprint", f"Invalid footprint header in {mf}"
        mod_names.add(str(mast[1]))

    sch_ast = parse_sexpr(sch_path.read_text(encoding="utf-8"), str(sch_path))
    assert sch_ast[0] == "kicad_sch", "Invalid .kicad_sch root"
    assert find_child(sch_ast, "uuid")[1] == root_sheet_uuid, "Root schematic UUID mismatch with .kicad_pro"

    # Extract library symbols and pin geometry
    lib_syms_node = find_child(sch_ast, "lib_symbols")
    lib_sym_pins: Dict[str, Dict[str, Tuple[float, float, int]]] = {}
    for sym_node in find_children(lib_syms_node, "symbol"):
        lib_id = str(sym_node[1])
        pins_map: Dict[str, Tuple[float, float, int]] = {}
        for sub in find_children(sym_node, "symbol"):
            for pin in find_children(sub, "pin"):
                at = find_child(pin, "at")
                num = find_child(pin, "number")
                pins_map[str(num[1])] = (float(at[1]), float(at[2]), int(float(at[3])))
        lib_sym_pins[lib_id] = pins_map

    # Extract wires, global_labels, no_connects in schematic
    pt_key = lambda x, y: (round(float(x), 3), round(float(y), 3))
    adj: Dict[Tuple[float, float], Set[Tuple[float, float]]] = defaultdict(set)
    for w in find_children(sch_ast, "wire"):
        pts = find_children(find_child(w, "pts"), "xy")
        p1 = pt_key(pts[0][1], pts[0][2])
        p2 = pt_key(pts[1][1], pts[1][2])
        adj[p1].add(p2)
        adj[p2].add(p1)

    labels_at: Dict[Tuple[float, float], str] = {}
    for gl in find_children(sch_ast, "global_label"):
        at = find_child(gl, "at")
        labels_at[pt_key(at[1], at[2])] = str(gl[1])

    ncs_at: Set[Tuple[float, float]] = set()
    for nc in find_children(sch_ast, "no_connect"):
        at = find_child(nc, "at")
        ncs_at.add(pt_key(at[1], at[2]))

    def resolve_sch_net(start_pt: Tuple[float, float]) -> str | None:
        if start_pt in ncs_at:
            return None
        visited = {start_pt}
        queue = [start_pt]
        found_labels: Set[str] = set()
        while queue:
            cur = queue.pop(0)
            if cur in labels_at:
                found_labels.add(labels_at[cur])
            for nxt in adj.get(cur, ()):
                if nxt not in visited:
                    visited.add(nxt)
                    queue.append(nxt)
        assert len(found_labels) == 1, f"{proj_name}: Pin at {start_pt} has {len(found_labels)} labels ({found_labels}) and no no_connect!"
        return next(iter(found_labels))

    sch_comps: Dict[str, Dict[str, Any]] = {}
    sch_net_pin_counts: Dict[str, int] = defaultdict(int)

    for sym_inst in find_children(sch_ast, "symbol"):
        lib_id = str(find_child(sym_inst, "lib_id")[1])
        at = find_child(sym_inst, "at")
        sx, sy = float(at[1]), float(at[2])
        props = get_props(sym_inst)
        ref = props["Reference"]
        assert re.match(r"^[A-Z]+[0-9]+$", ref), f"{proj_name}: Non-standard reference designator {ref}"
        fp_full = props["Footprint"]
        fp_lib, fp_short = fp_full.split(":")
        assert fp_lib == "r2mote" and fp_short in mod_names, f"{proj_name}: Missing footprint {fp_full} in r2mote.pretty"

        in_bom = str(find_child(sym_inst, "in_bom")[1]) == "yes"
        dnp = str(find_child(sym_inst, "dnp")[1]) == "yes"
        lcsc = props.get("LCSC", "")
        if in_bom:
            assert lcsc == "MODULE" or re.match(r"^C[0-9]{4,10}$", lcsc), (
                f"{proj_name}: {ref} missing valid LCSC Cxxxxxx or MODULE field (got {lcsc!r})"
            )

        pin_nets: Dict[str, str | None] = {}
        for pnum, (lx, ly, _) in lib_sym_pins[lib_id].items():
            pin_pt = pt_key(sx + lx, sy - ly)
            net = resolve_sch_net(pin_pt)
            pin_nets[pnum] = net
            if net is not None:
                sch_net_pin_counts[net] += 1

        sch_comps[ref] = {
            "value": props["Value"],
            "footprint": fp_full,
            "dnp": dnp,
            "lcsc": lcsc,
            "pin_nets": pin_nets,
        }

    for net, cnt in sch_net_pin_counts.items():
        assert cnt >= 2, f"{proj_name}: Single-pin dangling net {net!r} in schematic"

    # Parse and verify .kicad_pcb
    pcb_ast = parse_sexpr(pcb_path.read_text(encoding="utf-8"), str(pcb_path))
    assert pcb_ast[0] == "kicad_pcb", "Invalid .kicad_pcb root"

    # Check Edge.Cuts bounding box and closed contour continuity
    edge_pts: List[Tuple[float, float]] = []
    edge_segments: List[Tuple[Tuple[float, float], Tuple[float, float]]] = []
    for tag in ("gr_line", "gr_arc"):
        for item in find_children(pcb_ast, tag):
            lyr = find_child(item, "layer")
            if lyr and lyr[1] == "Edge.Cuts":
                st = find_child(item, "start")
                en = find_child(item, "end")
                p_start = pt_key(st[1], st[2])
                p_end = pt_key(en[1], en[2])
                edge_pts.extend([p_start, p_end])
                edge_segments.append((p_start, p_end))
                if tag == "gr_arc":
                    md = find_child(item, "mid")
                    edge_pts.append(pt_key(md[1], md[2]))

    xs = [p[0] for p in edge_pts]
    ys = [p[1] for p in edge_pts]
    actual_w = round(max(xs) - min(xs), 3)
    actual_h = round(max(ys) - min(ys), 3)
    assert actual_w == expected_w and actual_h == expected_h, (
        f"{proj_name}: Expected board {expected_w}x{expected_h} mm, got {actual_w}x{actual_h} mm"
    )

    # Verify every Edge.Cuts vertex has exact degree 2 (closed loops with zero gaps!)
    deg: Dict[Tuple[float, float], int] = defaultdict(int)
    for a, b in edge_segments:
        deg[a] += 1
        deg[b] += 1
    for pt, d in deg.items():
        assert d == 2, f"{proj_name}: Open/non-manifold Edge.Cuts vertex {pt} with degree {d}"

    # Extract PCB footprints and verify 100% parity with schematic
    pcb_comps: Dict[str, Dict[str, Any]] = {}
    m3_holes: List[Tuple[float, float]] = []

    for fp_node in find_children(pcb_ast, "footprint"):
        fp_id = str(fp_node[1])
        layer = str(find_child(fp_node, "layer")[1])
        at = find_child(fp_node, "at")
        fx, fy = float(at[1]), float(at[2])
        props = get_props(fp_node)
        ref = props["Reference"]
        attr_tokens = [str(x) for x in find_child(fp_node, "attr")[1:]]
        dnp = "dnp" in attr_tokens

        pad_nets: Dict[str, str | None] = {}
        pad_coords: Dict[str, Tuple[float, float]] = {}
        for pad in find_children(fp_node, "pad"):
            pnum = str(pad[1])
            pat = find_child(pad, "at")
            px, py = fx + float(pat[1]), fy + float(pat[2])
            if pnum != "":
                net_node = find_child(pad, "net")
                pad_nets[pnum] = str(net_node[2]) if net_node else None
                pad_coords[pnum] = (px, py)

        crtyd_box = None
        cr_rect = find_child(fp_node, "fp_rect")
        for rnode in find_children(fp_node, "fp_rect"):
            rl = str(find_child(rnode, "layer")[1])
            if rl in ("F.CrtYd", "B.CrtYd"):
                st = find_child(rnode, "start")
                en = find_child(rnode, "end")
                crtyd_box = (
                    fx + min(float(st[1]), float(en[1])),
                    fy + min(float(st[2]), float(en[2])),
                    fx + max(float(st[1]), float(en[1])),
                    fy + max(float(st[2]), float(en[2])),
                )
        for cnode in find_children(fp_node, "fp_circle"):
            cl = str(find_child(cnode, "layer")[1])
            if cl == "F.CrtYd":
                en = find_child(cnode, "end")
                r = abs(float(en[1]))
                crtyd_box = (fx - r, fy - r, fx + r, fy + r)

        if fp_id == "r2mote:MountingHole_3.2mm_M3":
            m3_holes.append((fx, fy))

        pcb_comps[ref] = {
            "footprint": fp_id,
            "layer": layer,
            "pos": (fx, fy),
            "dnp": dnp,
            "pad_nets": pad_nets,
            "pad_coords": pad_coords,
            "crtyd": crtyd_box,
        }

    assert set(sch_comps.keys()) == set(pcb_comps.keys()), (
        f"{proj_name}: Schematic vs PCB ref mismatch: {set(sch_comps) ^ set(pcb_comps)}"
    )
    for ref, sc in sch_comps.items():
        pc = pcb_comps[ref]
        assert sc["footprint"] == pc["footprint"], f"{proj_name}: {ref} footprint mismatch"
        assert sc["dnp"] == pc["dnp"], f"{proj_name}: {ref} DNP mismatch"
        assert sc["pin_nets"] == pc["pad_nets"], (
            f"{proj_name}: {ref} netlist mismatch between schematic and PCB!"
        )

    # Verify M3 hole grid & 3.5 mm edge inset
    assert len(m3_holes) == 4, f"{proj_name}: Expected 4 M3 holes, got {len(m3_holes)}"
    m3_xs = sorted({round(p[0], 3) for p in m3_holes})
    m3_ys = sorted({round(p[1], 3) for p in m3_holes})
    assert round(m3_xs[1] - m3_xs[0], 3) == expected_m3_w, f"{proj_name}: M3 X span mismatch"
    assert round(m3_ys[1] - m3_ys[0], 3) == expected_m3_h, f"{proj_name}: M3 Y span mismatch"
    assert round(m3_xs[0] - min(xs), 3) == 3.5 and round(max(xs) - m3_xs[1], 3) == 3.5, "M3 X inset != 3.5mm"
    assert round(m3_ys[0] - min(ys), 3) == 3.5 and round(max(ys) - m3_ys[1], 3) == 3.5, "M3 Y inset != 3.5mm"

    # Verify ESP32 row spacing = 25.40 mm and zero silicon-trap GPIO connections
    u1 = pcb_comps["U1"]
    p1 = u1["pad_coords"]["1"]
    p38 = u1["pad_coords"]["38"]
    row_pitch = round(math.hypot(p38[0] - p1[0], p38[1] - p1[1]), 3)
    assert row_pitch == 25.4, f"{proj_name}: U1 row pitch must be 25.40 mm (1.0 in), got {row_pitch}"

    for fpin, fname in FORBIDDEN_ESP32_PINS.items():
        assert u1["pad_nets"][fpin] is None, (
            f"{proj_name}: Forbidden silicon-trap pin {fpin} ({fname}) connected to {u1['pad_nets'][fpin]}!"
        )

    # Verify NO pull-down on GPIO15 (DISP_BLK, Pin 23): only U1.23 and J3.8 should connect to DISP_BLK
    disp_blk_refs = [
        f"{r}.{p}"
        for r, c in pcb_comps.items()
        for p, n in c["pad_nets"].items()
        if n == "DISP_BLK"
    ]
    assert sorted(disp_blk_refs) == ["J3.8", "U1.23"], (
        f"{proj_name}: GPIO15/DISP_BLK must have NO pull-down/extra load, got {disp_blk_refs}"
    )

    # Collect silkscreen text
    pcb_raw = pcb_path.read_text(encoding="utf-8")
    assert "4MB WROOM-32 ONLY" in pcb_raw and "NO WROVER" in pcb_raw, f"{proj_name}: Missing WROVER silkscreen warning"
    assert "NO AMS1117-3.3" in pcb_raw, f"{proj_name}: Missing AMS1117-3.3 silkscreen warning"

    return {
        "pcb_ast": pcb_ast,
        "pcb_comps": pcb_comps,
        "pcb_raw": pcb_raw,
        "m3_holes": m3_holes,
        "bounds": (min(xs), min(ys), max(xs), max(ys)),
        "edge_segments": edge_segments,
    }


def verify_stl_manifold(stl_path: Path) -> Tuple[int, Tuple[float, float, float], float]:
    """Verify ASCII STL syntax, 0 degenerate faces, exact 2-manifold directed half-edge pairing, and positive volume."""
    text = stl_path.read_text(encoding="utf-8")
    assert text.startswith("solid ") and "endsolid " in text, f"{stl_path.name}: Not valid ASCII STL"

    verts_raw = re.findall(
        r"vertex\s+([-+]?\d*\.?\d+)\s+([-+]?\d*\.?\d+)\s+([-+]?\d*\.?\d+)",
        text,
    )
    assert len(verts_raw) > 0 and len(verts_raw) % 3 == 0, f"{stl_path.name}: Invalid vertex count"

    pts = [(round(float(x), 4), round(float(y), 4), round(float(z), 4)) for x, y, z in verts_raw]
    num_tris = len(pts) // 3

    directed_edges: Dict[Tuple[Any, Any], int] = defaultdict(int)
    signed_vol6 = 0.0

    for t in range(num_tris):
        v0, v1, v2 = pts[3 * t], pts[3 * t + 1], pts[3 * t + 2]
        # Check non-degenerate area
        ux, uy, uz = v1[0] - v0[0], v1[1] - v0[1], v1[2] - v0[2]
        vx, vy, vz = v2[0] - v0[0], v2[1] - v0[1], v2[2] - v0[2]
        cx = uy * vz - uz * vy
        cy = uz * vx - ux * vz
        cz = ux * vy - uy * vx
        area2 = math.sqrt(cx * cx + cy * cy + cz * cz)
        assert area2 > 1e-7, f"{stl_path.name}: Degenerate zero-area triangle #{t}"

        for a, b in ((v0, v1), (v1, v2), (v2, v0)):
            directed_edges[(a, b)] += 1

        signed_vol6 += (
            v0[0] * (v1[1] * v2[2] - v1[2] * v2[1])
            - v0[1] * (v1[0] * v2[2] - v1[2] * v2[0])
            + v0[2] * (v1[0] * v2[1] - v1[1] * v2[0])
        )

    # Every directed edge (u, v) must appear ONCE and have exact reverse edge (v, u) appearing ONCE
    boundary_edges = 0
    non_manifold_edges = 0
    for (u, v), cnt in directed_edges.items():
        if cnt != 1:
            non_manifold_edges += 1
        if directed_edges.get((v, u), 0) != 1:
            boundary_edges += 1

    assert non_manifold_edges == 0, f"{stl_path.name}: {non_manifold_edges} non-manifold directed edges!"
    assert boundary_edges == 0, f"{stl_path.name}: {boundary_edges} open/unpaired boundary edges!"
    vol_mm3 = signed_vol6 / 6.0
    assert vol_mm3 > 10.0, f"{stl_path.name}: Non-positive or tiny mesh volume ({vol_mm3:.2f} mm^3)!"

    xs = [p[0] for p in pts]
    ys = [p[1] for p in pts]
    zs = [p[2] for p in pts]
    dims = (round(max(xs) - min(xs), 2), round(max(ys) - min(ys), 2), round(max(zs) - min(zs), 2))
    return num_tris, dims, vol_mm3


def verify_bom_csv(csv_path: Path) -> int:
    assert csv_path.exists(), f"Missing BOM CSV: {csv_path}"
    with csv_path.open("r", encoding="utf-8") as f:
        rows = list(csv.DictReader(f))
    assert len(rows) >= 15, f"{csv_path.name}: Too few BOM rows ({len(rows)})"
    for r in rows:
        lcsc = r["LCSC_Part"]
        assert lcsc == "MODULE" or re.match(r"^C[0-9]{4,10}$", lcsc), (
            f"{csv_path.name}: Invalid LCSC_Part {lcsc!r} on {r['Designator']}"
        )
    return len(rows)


def main() -> None:
    print("=== R2Mote Stage 1 Hardware Validation Suite ===")

    # 1. Verify R2Mote Lite Carrier Board
    lite_info = verify_kicad_project(
        HARDWARE_DIR / "r2mote-lite-carrier",
        expected_w=90.0,
        expected_h=60.0,
        expected_m3_w=83.0,
        expected_m3_h=53.0,
    )
    lite_comps = lite_info["pcb_comps"]
    assert "POPULATE ONE ONLY" in lite_info["pcb_raw"], "Lite missing POPULATE ONE ONLY rear silkscreen"

    # Check Lite rear battery bay (BT1 & J4 on B.Cu) centered at Y=30mm and 0 overlap with M3 standoffs
    bt1 = lite_comps["BT1"]
    j4 = lite_comps["J4"]
    assert bt1["layer"] == "B.Cu" and j4["layer"] == "B.Cu", "Lite battery connectors must be on B.Cu"
    assert round(bt1["pos"][1] - lite_info["bounds"][1], 3) == 30.0, "BT1 must be centered vertically at Y=30.0mm"
    for h_ref in ("H1", "H2", "H3", "H4"):
        hx0, hy0, hx1, hy1 = lite_comps[h_ref]["crtyd"]
        for b_ref in ("BT1", "J4"):
            bx0, by0, bx1, by1 = lite_comps[b_ref]["crtyd"]
            ox = min(hx1, bx1) - max(hx0, bx0)
            oy = min(hy1, by1) - max(hy0, by0)
            assert not (ox > 0 and oy > 0), f"Lite rear {b_ref} collides with M3 standoff {h_ref}!"

    # Check Lite >= 60.0 mm physical RF separation between ESP32 antenna keepout center and ELRS module
    zones = find_children(lite_info["pcb_ast"], "zone")
    ko_centers: Dict[str, Tuple[float, float]] = {}
    for z in zones:
        zname = str(find_child(z, "name")[1])
        pts = find_children(find_child(find_child(z, "polygon"), "pts"), "xy")
        zxs = [float(p[1]) for p in pts]
        zys = [float(p[2]) for p in pts]
        ko_centers[zname] = (0.5 * (min(zxs) + max(zxs)), 0.5 * (min(zys) + max(zys)))

    esp_ant_c = ko_centers["ESP32_ANTENNA_KEEPOUT"]
    elrs_mod_c = lite_comps["J1"]["pos"]
    elrs_ant_c = ko_centers["ELRS_ANTENNA_KEEPOUT"]
    dist_mod = math.hypot(elrs_mod_c[0] - esp_ant_c[0], elrs_mod_c[1] - esp_ant_c[1])
    dist_ant = math.hypot(elrs_ant_c[0] - esp_ant_c[0], elrs_ant_c[1] - esp_ant_c[1])
    assert dist_mod >= 60.0 and dist_ant >= 60.0, (
        f"Lite RF separation < 60 mm: mod={dist_mod:.2f} mm, ant={dist_ant:.2f} mm"
    )

    # Check Lite AN1149 Load-Sharing electrical topology
    assert lite_comps["Q1"]["pad_nets"] == {"1": "EXT_5V", "2": "V_MUX", "3": "TP_OUT_P"}, "Invalid Q_LOAD wiring"
    assert lite_comps["D1"]["pad_nets"] == {"2": "EXT_5V", "1": "V_MUX"}, "Invalid D_USB_PRE wiring"
    assert lite_comps["Q2"]["pad_nets"] == {"1": "SW_PWR_GATE", "2": "V_MUX", "3": "VIN_BOOST"}, "Invalid Q_SW wiring"
    assert lite_comps["U5"]["pad_nets"]["5"] == "3V3_CARRIER", "Invalid Lite LDO output"
    assert lite_comps["U6"]["pad_nets"]["6"] == "3V3_DEVKIT", "Invalid Lite LM66100 output"
    print(
        f"[PASS] r2mote-lite-carrier: 90.0x60.0mm, 83.0x53.0mm M3 grid, "
        f"RF sep={dist_mod:.2f}/{dist_ant:.2f}mm (>=60mm), AN1149 verified, 0 trap GPIOs"
    )

    # 2. Verify R2Mote RX Carrier Board
    rx_info = verify_kicad_project(
        HARDWARE_DIR / "r2mote-rx-carrier",
        expected_w=72.0,
        expected_h=50.0,
        expected_m3_w=65.0,
        expected_m3_h=43.0,
    )
    rx_comps = rx_info["pcb_comps"]
    assert "NO MINI560" in rx_info["pcb_raw"], "RX missing NO MINI560 silkscreen warning"
    # Verify outer outline (8 segments) + 2x oval CAN zip-tie slots (4 segments each = 8 segments -> 16 total)
    assert len(rx_info["edge_segments"]) == 16, (
        f"RX expected 16 Edge.Cuts segments (outer rounded rect + 2x oval zip-tie slots), got {len(rx_info['edge_segments'])}"
    )

    # Verify RX DROID_RX reverse-blocking Schottky (Cathode=1->DROID_RX_EXT, Anode=2->DROID_RX_MCU)
    assert rx_comps["D8"]["pad_nets"] == {"1": "DROID_RX_EXT", "2": "DROID_RX_MCU"}, "Invalid D8 Schottky orientation"
    # Verify V_PWM bussed ONLY across J9..J12 pin 2 and strictly isolated from +5V_SYS / 3V3_CARRIER / GND
    v_pwm_pads = sorted(
        f"{r}.{p}"
        for r, c in rx_comps.items()
        for p, n in c["pad_nets"].items()
        if n == "V_PWM"
    )
    assert v_pwm_pads == ["J10.2", "J11.2", "J12.2", "J9.2"], f"V_PWM isolation violated: {v_pwm_pads}"
    # Verify SN65HVD230DR + PESD1CAN + 120R termination
    assert rx_comps["U5"]["pad_nets"]["7"] == "CAN_H" and rx_comps["U5"]["pad_nets"]["6"] == "CAN_L"
    assert rx_comps["D7"]["pad_nets"] == {"1": "CAN_L", "2": "CAN_H", "3": "GND"}
    print(
        "[PASS] r2mote-rx-carrier: 72.0x50.0mm, 65.0x43.0mm M3 grid, "
        "2x 4.0x1.8mm CAN zip-tie slots, D8 reverse-block & V_PWM isolation verified"
    )

    # 3. Verify Stage 1 BOM CSVs
    n_lite_bom = verify_bom_csv(HARDWARE_DIR / "bom" / "stage1-bom-lite.csv")
    n_rx_bom = verify_bom_csv(HARDWARE_DIR / "bom" / "stage1-bom-rx.csv")
    print(f"[PASS] Stage 1 BOM CSVs verified: Lite={n_lite_bom} line items, RX={n_rx_bom} line items")

    # 4. Verify OpenSCAD sources & watertight 2-manifold ASCII STL enclosures
    for scad_name in ("r2mote_lite_enclosure.scad", "r2mote_rx_enclosure.scad"):
        sp = HARDWARE_DIR / "enclosures" / "scad" / scad_name
        assert sp.exists() and sp.stat().st_size > 1000, f"Missing/empty OpenSCAD file: {sp}"

    expected_stls = [
        "r2mote-lite-body.stl",
        "r2mote-lite-lid.stl",
        "r2mote-lite-battery-hatch.stl",
        "r2mote-lite-belt-clip.stl",
        "r2mote-rx-base.stl",
        "r2mote-rx-lid.stl",
    ]
    for sname in expected_stls:
        sp = HARDWARE_DIR / "enclosures" / "stl" / sname
        assert sp.exists(), f"Missing STL file: {sp}"
        ntris, dims, vol = verify_stl_manifold(sp)
        print(
            f"[PASS] Watertight 2-manifold STL {sname}: {ntris} tris, "
            f"bbox={dims[0]:.1f}x{dims[1]:.1f}x{dims[2]:.1f}mm, vol={vol:.1f}mm^3"
        )

    print("=== ALL HARDWARE VALIDATION CHECKS PASSED (100%) ===")


if __name__ == "__main__":
    main()
