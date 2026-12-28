// R2Mote Lite Stage 1 Carrier Board PETG Enclosure (Parametric OpenSCAD)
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
