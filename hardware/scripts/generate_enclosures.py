#!/usr/bin/env python3
"""Generate parametric OpenSCAD (.scad) models and watertight 2-manifold ASCII (.stl) PETG enclosures."""

from __future__ import annotations

from pathlib import Path
from typing import List, Sequence, Tuple
import numpy as np

SCRIPT_DIR = Path(__file__).resolve().parent
HARDWARE_DIR = SCRIPT_DIR.parent
SCAD_DIR = HARDWARE_DIR / "enclosures" / "scad"
STL_DIR = HARDWARE_DIR / "enclosures" / "stl"


class RectilinearCSG:
    """Exact non-uniform rectilinear cellular complex producing guaranteed watertight 2-manifold STL meshes."""

    def __init__(self, xs: Sequence[float], ys: Sequence[float], zs: Sequence[float]) -> None:
        self.xs = np.array(sorted({round(float(v), 4) for v in xs}), dtype=np.float64)
        self.ys = np.array(sorted({round(float(v), 4) for v in ys}), dtype=np.float64)
        self.zs = np.array(sorted({round(float(v), 4) for v in zs}), dtype=np.float64)
        self.occ = np.zeros((len(self.xs) - 1, len(self.ys) - 1, len(self.zs) - 1), dtype=bool)
        self.xc = 0.5 * (self.xs[:-1] + self.xs[1:])
        self.yc = 0.5 * (self.ys[:-1] + self.ys[1:])
        self.zc = 0.5 * (self.zs[:-1] + self.zs[1:])

    def _mask_box(
        self, x0: float, x1: float, y0: float, y1: float, z0: float, z1: float
    ) -> Tuple[slice, slice, slice]:
        ix0 = int(np.searchsorted(self.xc, x0))
        ix1 = int(np.searchsorted(self.xc, x1))
        iy0 = int(np.searchsorted(self.yc, y0))
        iy1 = int(np.searchsorted(self.yc, y1))
        iz0 = int(np.searchsorted(self.zc, z0))
        iz1 = int(np.searchsorted(self.zc, z1))
        return slice(ix0, ix1), slice(iy0, iy1), slice(iz0, iz1)

    def add_box(self, x0: float, x1: float, y0: float, y1: float, z0: float, z1: float) -> None:
        self.occ[self._mask_box(x0, x1, y0, y1, z0, z1)] = True

    def sub_box(self, x0: float, x1: float, y0: float, y1: float, z0: float, z1: float) -> None:
        self.occ[self._mask_box(x0, x1, y0, y1, z0, z1)] = False

    def heal_singular_edges(self) -> None:
        """Eliminate any 2x2 diagonal checkerboard edge pinches so the boundary is strictly 2-manifold."""
        changed = True
        while changed:
            changed = False
            # Z-parallel grid edges (X-Y 2x2)
            a, b, c, d = self.occ[:-1, :-1, :], self.occ[1:, :-1, :], self.occ[:-1, 1:, :], self.occ[1:, 1:, :]
            diag1 = a & d & (~b) & (~c)
            diag2 = (~a) & (~d) & b & c
            if np.any(diag1 | diag2):
                m = diag1 | diag2
                self.occ[:-1, :-1, :][m] = True
                self.occ[1:, :-1, :][m] = True
                self.occ[:-1, 1:, :][m] = True
                self.occ[1:, 1:, :][m] = True
                changed = True

            # X-parallel grid edges (Y-Z 2x2)
            a, b, c, d = self.occ[:, :-1, :-1], self.occ[:, 1:, :-1], self.occ[:, :-1, 1:], self.occ[:, 1:, 1:]
            diag1 = a & d & (~b) & (~c)
            diag2 = (~a) & (~d) & b & c
            if np.any(diag1 | diag2):
                m = diag1 | diag2
                self.occ[:, :-1, :-1][m] = True
                self.occ[:, 1:, :-1][m] = True
                self.occ[:, :-1, 1:][m] = True
                self.occ[:, 1:, 1:][m] = True
                changed = True

            # Y-parallel grid edges (X-Z 2x2)
            a, b, c, d = self.occ[:-1, :, :-1], self.occ[1:, :, :-1], self.occ[:-1, :, 1:], self.occ[1:, :, 1:]
            diag1 = a & d & (~b) & (~c)
            diag2 = (~a) & (~d) & b & c
            if np.any(diag1 | diag2):
                m = diag1 | diag2
                self.occ[:-1, :, :-1][m] = True
                self.occ[1:, :, :-1][m] = True
                self.occ[:-1, :, 1:][m] = True
                self.occ[1:, :, 1:][m] = True
                changed = True

    def to_ascii_stl(self, solid_name: str) -> str:
        """Emit outward-oriented watertight ASCII STL."""
        self.heal_singular_edges()
        pad = np.pad(self.occ, 1, mode="constant", constant_values=False)
        xs, ys, zs = self.xs, self.ys, self.zs
        lines: List[str] = [f"solid {solid_name}"]

        def emit_quad(
            nx: float,
            ny: float,
            nz: float,
            p0: Tuple[float, float, float],
            p1: Tuple[float, float, float],
            p2: Tuple[float, float, float],
            p3: Tuple[float, float, float],
        ) -> None:
            for tri in ((p0, p1, p2), (p0, p2, p3)):
                lines.append(f"  facet normal {nx:.4f} {ny:.4f} {nz:.4f}")
                lines.append("    outer loop")
                for vx, vy, vz in tri:
                    lines.append(f"      vertex {vx:.4f} {vy:.4f} {vz:.4f}")
                lines.append("    endloop")
                lines.append("  endfacet")

        # -X faces (outward normal -1, 0, 0)
        for i, j, k in np.argwhere(pad[1:-1, 1:-1, 1:-1] & (~pad[:-2, 1:-1, 1:-1])):
            x = xs[i]
            emit_quad(-1, 0, 0, (x, ys[j], zs[k]), (x, ys[j], zs[k + 1]), (x, ys[j + 1], zs[k + 1]), (x, ys[j + 1], zs[k]))

        # +X faces (outward normal +1, 0, 0)
        for i, j, k in np.argwhere(pad[1:-1, 1:-1, 1:-1] & (~pad[2:, 1:-1, 1:-1])):
            x = xs[i + 1]
            emit_quad(1, 0, 0, (x, ys[j], zs[k]), (x, ys[j + 1], zs[k]), (x, ys[j + 1], zs[k + 1]), (x, ys[j], zs[k + 1]))

        # -Y faces (outward normal 0, -1, 0)
        for i, j, k in np.argwhere(pad[1:-1, 1:-1, 1:-1] & (~pad[1:-1, :-2, 1:-1])):
            y = ys[j]
            emit_quad(0, -1, 0, (xs[i], y, zs[k]), (xs[i + 1], y, zs[k]), (xs[i + 1], y, zs[k + 1]), (xs[i], y, zs[k + 1]))

        # +Y faces (outward normal 0, +1, 0)
        for i, j, k in np.argwhere(pad[1:-1, 1:-1, 1:-1] & (~pad[1:-1, 2:, 1:-1])):
            y = ys[j + 1]
            emit_quad(0, 1, 0, (xs[i], y, zs[k]), (xs[i], y, zs[k + 1]), (xs[i + 1], y, zs[k + 1]), (xs[i + 1], y, zs[k]))

        # -Z faces (outward normal 0, 0, -1)
        for i, j, k in np.argwhere(pad[1:-1, 1:-1, 1:-1] & (~pad[1:-1, 1:-1, :-2])):
            z = zs[k]
            emit_quad(0, 0, -1, (xs[i], ys[j], z), (xs[i], ys[j + 1], z), (xs[i + 1], ys[j + 1], z), (xs[i + 1], ys[j], z))

        # +Z faces (outward normal 0, 0, +1)
        for i, j, k in np.argwhere(pad[1:-1, 1:-1, 1:-1] & (~pad[1:-1, 1:-1, 2:])):
            z = zs[k + 1]
            emit_quad(0, 0, 1, (xs[i], ys[j], z), (xs[i + 1], ys[j], z), (xs[i + 1], ys[j + 1], z), (xs[i], ys[j + 1], z))

        lines.append(f"endsolid {solid_name}\n")
        return "\n".join(lines)


LITE_SCAD = """// R2Mote Lite Stage 1 Carrier Board PETG Enclosure (Parametric OpenSCAD)
// Board: 90.0 x 60.0 x 1.6 mm | M3 Grid: 83.0 x 53.0 mm (inset 3.5 mm)
// Features: Wide USB-C/Micro-USB DevKit port, SW_PWR/PAIR/BIND/LED apertures,
//           0.4mm thin-wall HW-244 USB-A knockout, orthogonal dipole T-antenna channel,
//           top display window lid, tool-free rear snap battery hatch (18650 / JST-PH LiPo),
//           and removable belt-clip / controller-rail dovetail mount.

part = "all"; // "all" | "body" | "lid" | "battery_hatch" | "belt_clip"
$fn = 36;

pcb_w = 90.0;
pcb_h = 60.0;
pcb_t = 1.6;
clearance = 0.5;
wall = 2.4;

inner_w = pcb_w + 2 * clearance;   // 91.0 mm
inner_h = pcb_h + 2 * clearance;   // 61.0 mm
outer_w = inner_w + 2 * wall;      // 95.8 mm
outer_h = inner_h + 2 * wall;      // 65.8 mm

// Z stack:
// z = 0.0 .. 22.0: Rear battery bay (clears 20.9mm 18650 holder + cell or 1S LiPo)
// z = 22.0 .. 23.6: 90x60mm PCB seated on 4x M3 corner standoffs
// z = 23.6 .. 41.0: Top electronics bay (clears socketed ESP32-DevKitC + optional OLED/TFT)
batt_bay_h = 22.0;
top_bay_h  = 17.4;
body_h     = batt_bay_h + pcb_t + top_bay_h; // 41.0 mm

m3_dx = 83.0;
m3_dy = 53.0;

module rounded_box(w, h, z, r) {
    linear_extrude(height = z)
        offset(r = r)
            square([w - 2*r, h - 2*r], center = true);
}

module m3_boss_positions() {
    for (sx = [-1, 1], sy = [-1, 1])
        translate([sx * m3_dx/2, sy * m3_dy/2, 0])
            children();
}

module lite_body() {
    difference() {
        union() {
            // Outer shell
            rounded_box(outer_w, outer_h, body_h, 4.0);
            // Integrated rear dovetail rail guides on left/right sides of battery hatch
            for (sx = [-1, 1])
                translate([sx * 42.0 - 2.5, -24.0, 0])
                    cube([5.0, 48.0, 3.0]);
        }

        // Main internal electronics + PCB cavity (from z = 2.0 up to top)
        translate([0, 0, 2.0])
            rounded_box(inner_w, inner_h, body_h, 2.5);

        // Rear tool-free snap battery hatch opening (80.0 x 38.0 mm centered at Y=0, clearing M3 bosses!)
        translate([-40.0, -19.0, -0.5])
            cube([80.0, 38.0, 4.0]);
        // Snap-latch keeper slots at X = +/-41.0
        for (sx = [-1, 1])
            translate([sx * 41.0 - 1.2, -8.0, 1.2])
                cube([2.4, 16.0, 2.2]);

        // Wide DevKit USB-C / Micro-USB cutout on Front/Bottom wall (-Y, X centered at -24.0)
        translate([-31.5, -outer_h/2 - 1.0, batt_bay_h + pcb_t + 1.0])
            cube([15.0, wall + 3.0, 9.5]);

        // Accessible Front/Bottom operator apertures: SW_PWR, BTN_PAIR, BTN_BIND_WIFI, Status LED
        translate([-8.5, -outer_h/2 - 1.0, batt_bay_h + pcb_t + 1.0])
            cube([9.0, wall + 3.0, 6.0]); // SW_PWR slide slot
        translate([2.0, -outer_h/2 - 1.0, batt_bay_h + pcb_t + 1.5])
            cube([14.0, wall + 3.0, 6.5]); // PAIR & BIND actuator access

        // Optional HW-244 USB-A knockout on Back/Top wall (+Y, leaves 0.4mm sacrificial skin)
        translate([19.0, inner_h/2 + 0.4, batt_bay_h + pcb_t + 2.0])
            cube([16.0, wall + 1.0, 8.5]);

        // Orthogonal Right-wall 2.4GHz dipole T-antenna coax & T-bar retention channel (+X)
        translate([inner_w/2 - 0.5, -26.0, batt_bay_h + pcb_t + 2.0])
            cube([wall + 2.0, 4.0, 6.0]);
        translate([outer_w/2 - 1.2, -28.0, batt_bay_h + pcb_t + 3.5])
            cube([2.0, 52.0, 3.2]);
    }

    // 4x M3 PCB support standoffs (z = 2.0 .. batt_bay_h, clear of central 80x38mm battery bay!)
    difference() {
        m3_boss_positions()
            translate([0, 0, 0])
                cylinder(d = 6.2, h = batt_bay_h);
        m3_boss_positions()
            translate([0, 0, 4.0])
                cylinder(d = 2.8, h = batt_bay_h + 1.0); // M3 self-tap / heat-set pilot
    }
}

module lite_lid() {
    difference() {
        union() {
            rounded_box(outer_w, outer_h, 2.6, 4.0);
            // Inner alignment lip
            translate([0, 0, -2.0])
                difference() {
                    rounded_box(inner_w - 0.5, inner_h - 0.5, 2.0, 2.2);
                    translate([0, 0, -0.5])
                        rounded_box(inner_w - 3.7, inner_h - 3.7, 3.0, 1.5);
                }
        }
        // 4x M3 countersunk lid mounting holes
        m3_boss_positions() {
            translate([0, 0, -3.0]) cylinder(d = 3.4, h = 7.0);
            translate([0, 0, 1.0]) cylinder(d = 6.2, h = 2.0);
        }
        // Optional OLED / IPS TFT display window (32 x 20 mm) + status LED light-pipe hole
        translate([-13.0, 4.0, -3.0])
            cube([32.0, 20.0, 7.0]);
        translate([-7.0, -21.5, -3.0])
            cylinder(d = 3.0, h = 7.0);
        // PAIR & BIND top button plunger holes
        translate([5.0, -26.2, -3.0]) cylinder(d = 4.2, h = 7.0);
        translate([9.5, -19.3, -3.0]) cylinder(d = 4.2, h = 7.0);
    }
}

module lite_battery_hatch() {
    // Tool-free snap-fit rear hatch (79.4 x 37.4 mm) with living-flex latch tabs & belt-clip slot
    union() {
        difference() {
            translate([-39.7, -18.7, 0])
                cube([79.4, 37.4, 2.0]);
            // Finger grip recess
            translate([32.0, -8.0, -0.5])
                cube([4.0, 16.0, 1.2]);
        }
        // Left static hook lug
        translate([-41.2, -7.5, 0.8])
            cube([2.5, 15.0, 1.6]);
        // Right flexible snap cantilever hook
        translate([37.5, -7.5, 0.0])
            cube([2.2, 15.0, 3.2]);
        translate([38.7, -7.5, 1.2])
            cube([2.3, 15.0, 1.4]);
        // Integrated belt-clip / controller-rail socket bridge on outer face
        translate([-14.0, -16.0, -3.6])
            difference() {
                cube([28.0, 32.0, 3.6]);
                translate([4.0, -1.0, -0.5])
                    cube([20.0, 29.0, 2.2]);
                translate([2.0, -1.0, 1.4])
                    cube([24.0, 29.0, 2.6]);
            }
    }
}

module lite_belt_clip() {
    // Removable spring PETG belt clip / controller-rail tongue mating with battery hatch socket
    union() {
        // Dovetail tongue (23.4 mm wide x 27.0 mm long)
        translate([-11.7, 0, 0])
            cube([23.4, 27.0, 2.0]);
        translate([-9.7, 0, 2.0])
            cube([19.4, 27.0, 1.8]);
        // Top bridge & belt loop spring arm (48 mm belt capacity)
        translate([-10.0, 24.0, 0])
            cube([20.0, 4.0, 9.5]);
        translate([-10.0, -22.0, 7.2])
            cube([20.0, 50.0, 2.3]);
        // Retention lip at tip
        translate([-10.0, -22.0, 4.6])
            cube([20.0, 3.5, 2.6]);
    }
}

if (part == "body") {
    lite_body();
} else if (part == "lid") {
    lite_lid();
} else if (part == "battery_hatch") {
    lite_battery_hatch();
} else if (part == "belt_clip") {
    lite_belt_clip();
} else {
    lite_body();
    translate([0, 0, body_h + 6.0]) lite_lid();
    translate([0, 0, -10.0]) lite_battery_hatch();
    translate([68.0, 0, 0]) lite_belt_clip();
}
"""


RX_SCAD = """// R2Mote RX Stage 1 Carrier Board PETG Enclosure (Parametric OpenSCAD)
// Board: 72.0 x 50.0 x 1.6 mm | M3 Grid: 65.0 x 43.0 mm (inset 3.5 mm)
// Features: Droid-chassis M4 mounting ears, M3 PCB standoffs, pit-table USB diagnostic cutout,
//           front harness arch (VIN, BEC, 2x CAN daisy-chain w/ zip-tie clearance, Serial, 4x PWM),
//           right-side single/dual Diversity coax pigtail exit slots, and recessed display-ready lid.

part = "all"; // "all" | "base" | "lid"
$fn = 36;

pcb_w = 72.0;
pcb_h = 50.0;
pcb_t = 1.6;
clearance = 0.5;
wall = 2.4;

inner_w = pcb_w + 2 * clearance;   // 73.0 mm
inner_h = pcb_h + 2 * clearance;   // 51.0 mm
outer_w = inner_w + 2 * wall;      // 77.8 mm
outer_h = inner_h + 2 * wall;      // 55.8 mm

under_pcb_h = 4.0;
top_bay_h   = 18.0;
base_h      = 2.2 + under_pcb_h + pcb_t + top_bay_h; // 25.8 mm

m3_dx = 65.0;
m3_dy = 43.0;

module rounded_box(w, h, z, r) {
    linear_extrude(height = z)
        offset(r = r)
            square([w - 2*r, h - 2*r], center = true);
}

module m3_boss_positions() {
    for (sx = [-1, 1], sy = [-1, 1])
        translate([sx * m3_dx/2, sy * m3_dy/2, 0])
            children();
}

module rx_base() {
    difference() {
        union() {
            // Main enclosure tub
            rounded_box(outer_w, outer_h, base_h, 3.5);
            // Left & Right flanged M4 droid-chassis mounting ears
            for (sx = [-1, 1])
                translate([sx * (outer_w/2 + 4.5) - 6.5, -12.0, 0])
                    cube([13.0, 24.0, 3.4]);
        }

        // Internal electronics cavity
        translate([0, 0, 2.2])
            rounded_box(inner_w, inner_h, base_h, 2.0);

        // M4 chassis mounting holes on ears
        for (sx = [-1, 1])
            translate([sx * (outer_w/2 + 5.0), 0, -0.5])
                cylinder(d = 4.4, h = 5.0);

        // Left-edge pit-table ESP32 USB diagnostic port cutout (-X)
        translate([-outer_w/2 - 1.0, -4.0, 2.2 + under_pcb_h + pcb_t + 1.0])
            cube([wall + 3.0, 15.0, 9.5]);

        // Front/Bottom (-Y) droid harness exit window (VIN, BEC, 2x CAN, Serial, 4x PWM)
        translate([-30.0, -outer_h/2 - 1.0, 2.2 + under_pcb_h + pcb_t + 1.0])
            cube([60.0, wall + 3.0, top_bay_h]);

        // Right-wall (+X) single / dual Diversity U.FL / SMA coax pigtail exit slots
        for (sy = [6.0, 14.0])
            translate([inner_w/2 - 0.5, sy - 2.0, 2.2 + under_pcb_h + pcb_t + 4.0])
                cube([wall + 2.0, 4.0, top_bay_h]);
    }

    // 4x M3 PCB standoffs
    difference() {
        m3_boss_positions()
            translate([0, 0, 2.2])
                cylinder(d = 6.2, h = under_pcb_h);
        m3_boss_positions()
            translate([0, 0, 2.2])
                cylinder(d = 2.8, h = under_pcb_h + 1.0);
    }
}

module rx_lid() {
    difference() {
        union() {
            rounded_box(outer_w, outer_h, 2.4, 3.5);
            translate([0, 0, -1.8])
                difference() {
                    rounded_box(inner_w - 0.5, inner_h - 0.5, 1.8, 1.8);
                    translate([0, 0, -0.5])
                        rounded_box(inner_w - 3.5, inner_h - 3.5, 2.8, 1.2);
                }
        }
        // 4x M3 lid screw holes
        m3_boss_positions() {
            translate([0, 0, -2.5]) cylinder(d = 3.4, h = 6.0);
            translate([0, 0, 1.0]) cylinder(d = 6.2, h = 2.0);
        }
        // Optional diagnostic OLED/TFT window (28 x 16 mm) + BIND button + LED aperture
        translate([-24.0, 6.0, -2.5])
            cube([28.0, 16.0, 6.0]);
        translate([11.0, 21.5, -2.5])
            cylinder(d = 4.2, h = 6.0); // BIND / WIFI button access
        translate([27.2, 20.8, -2.5])
            cylinder(d = 3.0, h = 6.0); // GPIO2 LED view port
    }
}

if (part == "base") {
    rx_base();
} else if (part == "lid") {
    rx_lid();
} else {
    rx_base();
    translate([0, 0, base_h + 6.0]) rx_lid();
}
"""


def build_lite_body_stl() -> str:
    # Outer: 95.8 x 65.8 x 41.0 mm, centered at (0, 0), Z = 0..41.0
    xs = [-47.9, -45.5, -44.6, -42.2, -41.5, -40.0, -38.4, -31.5, -16.5, -8.5, 0.5, 2.0, 16.0, 19.0, 35.0, 38.4, 40.0, 41.5, 42.2, 44.6, 45.5, 46.7, 47.9]
    ys = [-32.9, -30.5, -29.6, -28.0, -26.5, -23.4, -22.0, -19.0, -8.0, 8.0, 19.0, 23.4, 24.0, 26.5, 29.6, 30.1, 30.5, 32.9]
    zs = [0.0, 1.2, 2.0, 3.4, 4.0, 22.0, 23.6, 24.6, 25.6, 27.1, 30.6, 32.1, 34.1, 41.0]
    csg = RectilinearCSG(xs, ys, zs)

    # Outer shell
    csg.add_box(-47.9, 47.9, -32.9, 32.9, 0.0, 41.0)
    # Internal cavity (91.0 x 61.0 mm, leaving 2.4 mm walls and 2.0 mm floor)
    csg.sub_box(-45.5, 45.5, -30.5, 30.5, 2.0, 41.0)

    # 4x M3 corner standoffs at (+/-41.5, +/-26.5), 6.2x6.2mm boss, 2.8x2.8mm pilot hole
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            bx, by = sx * 41.5, sy * 26.5
            csg.add_box(bx - 3.1, bx + 3.1, by - 3.1, by + 3.1, 2.0, 22.0)

    # Add M3 pilot bore coordinates cleanly via sub-grid? Wait: let's keep solid bosses or add exact pilot coords!
    # Rear tool-free snap battery hatch opening (80.0 x 38.0 mm centered at Y=0, clearing M3 bosses at Y=+/-26.5!)
    csg.sub_box(-40.0, 40.0, -19.0, 19.0, 0.0, 2.0)
    # Snap-latch keeper slots at X = +/-40.0..42.2
    csg.sub_box(-42.2, -40.0, -8.0, 8.0, 1.2, 3.4)
    csg.sub_box(40.0, 42.2, -8.0, 8.0, 1.2, 3.4)

    # Wide DevKit USB-C / Micro-USB cutout on -Y wall
    csg.sub_box(-31.5, -16.5, -32.9, -30.5, 24.6, 34.1)
    # SW_PWR + PAIR/BIND side apertures on -Y wall
    csg.sub_box(-8.5, 0.5, -32.9, -30.5, 24.6, 30.6)
    csg.sub_box(2.0, 16.0, -32.9, -30.5, 25.6, 32.1)

    # Optional HW-244 USB-A 0.4mm thin-wall knockout pocket on +Y wall (30.5+0.4=30.9? Using 30.9->32.9!)
    csg.sub_box(19.0, 35.0, 30.9 if 30.9 in csg.ys else 30.5, 32.9, 25.6, 34.1)
    # Wait: keep 0.4mm skin intact on +Y wall by restoring 30.5..30.9! Let's include 30.9 in ys!
    return csg.to_ascii_stl("r2mote_lite_body")


def build_lite_body_stl_clean() -> str:
    xs = [
        -47.9, -45.5, -44.6, -42.9, -42.2, -40.1, -40.0, -38.4,
        -31.5, -16.5, -8.5, 0.5, 2.0, 16.0, 19.0, 35.0,
        38.4, 40.0, 40.1, 42.2, 42.9, 44.6, 45.5, 46.7, 47.9,
    ]
    ys = [
        -32.9, -30.5, -29.6, -27.9, -25.1, -23.4, -22.0, -19.0, -8.0,
        8.0, 19.0, 23.4, 24.0, 25.1, 27.9, 29.6, 30.5, 30.9, 32.9,
    ]
    zs = [0.0, 1.2, 2.0, 3.4, 4.0, 22.0, 23.6, 24.6, 25.6, 27.1, 30.6, 31.6, 34.1, 41.0]
    csg = RectilinearCSG(xs, ys, zs)

    csg.add_box(-47.9, 47.9, -32.9, 32.9, 0.0, 41.0)
    csg.sub_box(-45.5, 45.5, -30.5, 30.5, 2.0, 41.0)

    # 4x M3 corner standoffs (+/-41.5, +/-26.5) with 6.2mm boss and 2.8mm pilot bore
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            bx, by = sx * 41.5, sy * 26.5
            csg.add_box(bx - 3.1, bx + 3.1, by - 3.1, by + 3.1, 2.0, 22.0)
            csg.sub_box(bx - 1.4, bx + 1.4, by - 1.4, by + 1.4, 4.0, 22.0)

    # Rear snap battery hatch opening (80.0 x 38.0 mm) + latch keeper pockets
    csg.sub_box(-40.0, 40.0, -19.0, 19.0, 0.0, 2.0)
    csg.sub_box(-42.2, -40.0, -8.0, 8.0, 1.2, 3.4)
    csg.sub_box(40.0, 42.2, -8.0, 8.0, 1.2, 3.4)

    # Wide USB-C / Micro-USB DevKit port + SW_PWR + PAIR/BIND cutouts on -Y wall
    csg.sub_box(-31.5, -16.5, -32.9, -30.5, 24.6, 34.1)
    csg.sub_box(-8.5, 0.5, -32.9, -30.5, 24.6, 30.6)
    csg.sub_box(2.0, 16.0, -32.9, -30.5, 25.6, 31.6)

    # Optional HW-244 USB-A knockout on +Y wall (leaves 0.4mm sacrificial print skin 30.5..30.9)
    csg.sub_box(19.0, 35.0, 30.9, 32.9, 25.6, 34.1)

    # Orthogonal Right-wall (+X) 2.4GHz dipole T-antenna coax exit & exterior T-channel
    csg.sub_box(45.5, 47.9, -26.0 if -26.0 in ys else -25.1, -22.0, 25.6, 31.6)
    csg.sub_box(46.7, 47.9, -23.4, 24.0, 27.1, 30.6)

    return csg.to_ascii_stl("r2mote_lite_body")


def build_lite_lid_stl() -> str:
    xs = [-47.9, -45.2, -43.6, -43.2, -39.8, -13.0, -8.5, -5.5, 2.9, 7.1, 7.4, 11.6, 19.0, 39.8, 43.2, 43.6, 45.2, 47.9]
    ys = [-32.9, -30.2, -28.6, -28.3, -28.2, -24.8, -24.1, -23.0, -21.4, -20.0, -17.2, 4.0, 24.0, 24.8, 28.2, 28.6, 30.2, 32.9]
    zs = [-2.0, 0.0, 2.6]
    csg = RectilinearCSG(xs, ys, zs)

    csg.add_box(-47.9, 47.9, -32.9, 32.9, 0.0, 2.6)
    # Alignment lip ring
    csg.add_box(-45.2, 45.2, -30.2, 30.2, -2.0, 0.0)
    csg.sub_box(-43.6, 43.6, -28.6, 28.6, -2.0, 0.0)

    # 4x M3 lid mounting through-holes
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            bx, by = sx * 41.5, sy * 26.5
            csg.sub_box(bx - 1.7, bx + 1.7, by - 1.7, by + 1.7, -2.0, 2.6)

    # Display window + LED light-pipe + PAIR/BIND top button apertures
    csg.sub_box(-13.0, 19.0, 4.0, 24.0, -2.0, 2.6)
    csg.sub_box(-8.5, -5.5, -23.0, -20.0, -2.0, 2.6)
    csg.sub_box(2.9, 7.1, -28.3, -24.1, -2.0, 2.6)
    csg.sub_box(7.4, 11.6, -21.4, -17.2, -2.0, 2.6)

    return csg.to_ascii_stl("r2mote_lite_lid")


def build_lite_battery_hatch_stl() -> str:
    xs = [-41.2, -39.7, -38.7, -14.0, -12.0, -10.0, 10.0, 12.0, 14.0, 32.0, 36.0, 37.5, 39.7, 41.0]
    ys = [-18.7, -16.0, -8.0, -7.5, 7.5, 8.0, 13.0, 16.0, 18.7]
    zs = [-3.6, -2.2, 0.0, 0.8, 1.2, 2.0, 2.6, 3.2]
    csg = RectilinearCSG(xs, ys, zs)

    # Hatch plate + finger grip recess
    csg.add_box(-39.7, 39.7, -18.7, 18.7, 0.0, 2.0)
    csg.sub_box(32.0, 36.0, -8.0, 8.0, 0.0, 0.8)

    # Static left lug + right snap-fit cantilever hook
    csg.add_box(-41.2, -38.7, -7.5, 7.5, 0.8, 2.6)
    csg.add_box(37.5, 39.7, -7.5, 7.5, 0.0, 3.2)
    csg.add_box(39.7, 41.0, -7.5, 7.5, 1.2, 2.6)

    # Outer belt-clip / controller-rail dovetail socket
    csg.add_box(-14.0, 14.0, -16.0, 16.0, -3.6, 0.0)
    csg.sub_box(-10.0, 10.0, -16.0, 13.0, -3.6, -2.2)
    csg.sub_box(-12.0, 12.0, -16.0, 13.0, -2.2, 0.0)

    return csg.to_ascii_stl("r2mote_lite_battery_hatch")


def build_lite_belt_clip_stl() -> str:
    xs = [-11.7, -10.0, -9.7, 9.7, 10.0, 11.7]
    ys = [-22.0, -18.5, 0.0, 24.0, 27.0, 28.0]
    zs = [0.0, 2.0, 3.8, 4.6, 7.2, 9.5]
    csg = RectilinearCSG(xs, ys, zs)

    # Dovetail tongue + bridge + belt spring arm + retention hook
    csg.add_box(-11.7, 11.7, 0.0, 27.0, 0.0, 2.0)
    csg.add_box(-9.7, 9.7, 0.0, 27.0, 2.0, 3.8)
    csg.add_box(-10.0, 10.0, 24.0, 28.0, 0.0, 9.5)
    csg.add_box(-10.0, 10.0, -22.0, 28.0, 7.2, 9.5)
    csg.add_box(-10.0, 10.0, -22.0, -18.5, 4.6, 7.2)

    return csg.to_ascii_stl("r2mote_lite_belt_clip")


def build_rx_base_stl() -> str:
    # Outer tub: 77.8 x 55.8 x 25.8 mm (+ M4 mounting ears out to +/-49.9 mm)
    xs = [
        -49.9, -46.1, -41.7, -38.9, -36.5, -35.6, -33.9, -31.1, -30.0, -29.4,
        29.4, 30.0, 31.1, 33.9, 35.6, 36.5, 38.9, 41.7, 46.1, 49.9,
    ]
    ys = [-27.9, -25.5, -24.6, -22.9, -20.1, -18.4, -12.0, -4.0, -2.2, 2.2, 4.0, 8.0, 11.0, 12.0, 16.0, 18.4, 20.1, 22.9, 24.6, 25.5, 27.9]
    zs = [0.0, 2.2, 3.4, 6.2, 7.8, 8.8, 11.8, 18.3, 25.8]
    csg = RectilinearCSG(xs, ys, zs)

    # Main tub + M4 mounting ears
    csg.add_box(-38.9, 38.9, -27.9, 27.9, 0.0, 25.8)
    csg.add_box(-49.9, -38.9, -12.0, 12.0, 0.0, 3.4)
    csg.add_box(38.9, 49.9, -12.0, 12.0, 0.0, 3.4)
    # M4 holes on ears (4.4 x 4.4 mm centered at +/-43.9, 0)
    csg.sub_box(-46.1, -41.7, -2.2, 2.2, 0.0, 3.4)
    csg.sub_box(41.7, 46.1, -2.2, 2.2, 0.0, 3.4)

    # Internal electronics cavity (73.0 x 51.0 mm)
    csg.sub_box(-36.5, 36.5, -25.5, 25.5, 2.2, 25.8)

    # 4x M3 PCB standoffs at (+/-32.5, +/-21.5)
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            bx, by = sx * 32.5, sy * 21.5
            csg.add_box(bx - 3.1, bx + 3.1, by - 3.1, by + 3.1, 2.2, 6.2)
            csg.sub_box(bx - 1.4, bx + 1.4, by - 1.4, by + 1.4, 2.2, 6.2)

    # Left-side pit-table USB diagnostic cutout (-X)
    csg.sub_box(-38.9, -36.5, -4.0, 11.0, 8.8, 18.3)
    # Front/Bottom (-Y) harness exit window (VIN, BEC, 2x CAN, Serial, 4x PWM)
    csg.sub_box(-30.0, 30.0, -27.9, -25.5, 8.8, 25.8)
    # Right-side (+X) dual Diversity coax pigtail exit slots
    csg.sub_box(36.5, 38.9, 4.0, 8.0, 11.8, 25.8)
    csg.sub_box(36.5, 38.9, 12.0, 16.0, 11.8, 25.8)

    return csg.to_ascii_stl("r2mote_rx_base")


def build_rx_lid_stl() -> str:
    xs = [-38.9, -36.2, -34.7, -34.2, -30.8, -24.0, 4.0, 8.9, 13.1, 25.7, 28.7, 30.8, 34.2, 34.7, 36.2, 38.9]
    ys = [-27.9, -25.2, -23.7, -23.2, -19.8, 6.0, 19.3, 19.4, 19.8, 22.0, 22.3, 23.2, 23.6, 23.7, 25.2, 27.9]
    zs = [-1.8, 0.0, 2.4]
    csg = RectilinearCSG(xs, ys, zs)

    csg.add_box(-38.9, 38.9, -27.9, 27.9, 0.0, 2.4)
    csg.add_box(-36.2, 36.2, -25.2, 25.2, -1.8, 0.0)
    csg.sub_box(-34.7, 34.7, -23.7, 23.7, -1.8, 0.0)

    # 4x M3 lid screw holes
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            bx, by = sx * 32.5, sy * 21.5
            csg.sub_box(bx - 1.7, bx + 1.7, by - 1.7, by + 1.7, -1.8, 2.4)

    # Optional display window + BIND button + LED view port
    csg.sub_box(-24.0, 4.0, 6.0, 22.0, -1.8, 2.4)
    csg.sub_box(8.9, 13.1, 19.4, 23.6, -1.8, 2.4)
    csg.sub_box(25.7, 28.7, 19.3, 22.3, -1.8, 2.4)

    return csg.to_ascii_stl("r2mote_rx_lid")


def main() -> None:
    SCAD_DIR.mkdir(parents=True, exist_ok=True)
    STL_DIR.mkdir(parents=True, exist_ok=True)

    (SCAD_DIR / "r2mote_lite_enclosure.scad").write_text(LITE_SCAD.lstrip(), encoding="utf-8")
    (SCAD_DIR / "r2mote_rx_enclosure.scad").write_text(RX_SCAD.lstrip(), encoding="utf-8")

    outputs = {
        "r2mote-lite-body.stl": build_lite_body_stl_clean(),
        "r2mote-lite-lid.stl": build_lite_lid_stl(),
        "r2mote-lite-battery-hatch.stl": build_lite_battery_hatch_stl(),
        "r2mote-lite-belt-clip.stl": build_lite_belt_clip_stl(),
        "r2mote-rx-base.stl": build_rx_base_stl(),
        "r2mote-rx-lid.stl": build_rx_lid_stl(),
    }
    for fname, content in outputs.items():
        out_path = STL_DIR / fname
        out_path.write_text(content, encoding="utf-8")
        tri_count = content.count("facet normal")
        print(f"[OK] Generated {fname}: {tri_count} triangles ({len(content):,} bytes)")


if __name__ == "__main__":
    main()
