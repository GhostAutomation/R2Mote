// R2Mote RX Stage 1 Carrier Board PETG Enclosure (Parametric OpenSCAD)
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
