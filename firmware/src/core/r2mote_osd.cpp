#include "r2mote_osd.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace r2mote {

namespace {

// Crisp 5x7 printable ASCII bitmap font (0x20..0x7E, 5 vertical column bytes per glyph, bit0 = top row)
constexpr uint8_t kFont5x7[95][5] = {
    {0x00, 0x00, 0x00, 0x00, 0x00},  // 0x20 ' '
    {0x00, 0x00, 0x5F, 0x00, 0x00},  // 0x21 '!'
    {0x00, 0x07, 0x00, 0x07, 0x00},  // 0x22 '"'
    {0x14, 0x7F, 0x14, 0x7F, 0x14},  // 0x23 '#'
    {0x24, 0x2A, 0x7F, 0x2A, 0x12},  // 0x24 '$'
    {0x23, 0x13, 0x08, 0x64, 0x62},  // 0x25 '%'
    {0x36, 0x49, 0x55, 0x22, 0x50},  // 0x26 '&'
    {0x00, 0x05, 0x03, 0x00, 0x00},  // 0x27 '''
    {0x00, 0x1C, 0x22, 0x41, 0x00},  // 0x28 '('
    {0x00, 0x41, 0x22, 0x1C, 0x00},  // 0x29 ')'
    {0x14, 0x08, 0x3E, 0x08, 0x14},  // 0x2A '*'
    {0x08, 0x08, 0x3E, 0x08, 0x08},  // 0x2B '+'
    {0x00, 0x50, 0x30, 0x00, 0x00},  // 0x2C ','
    {0x08, 0x08, 0x08, 0x08, 0x08},  // 0x2D '-'
    {0x00, 0x60, 0x60, 0x00, 0x00},  // 0x2E '.'
    {0x20, 0x10, 0x08, 0x04, 0x02},  // 0x2F '/'
    {0x3E, 0x51, 0x49, 0x45, 0x3E},  // 0x30 '0'
    {0x00, 0x42, 0x7F, 0x40, 0x00},  // 0x31 '1'
    {0x42, 0x61, 0x51, 0x49, 0x46},  // 0x32 '2'
    {0x21, 0x41, 0x45, 0x4B, 0x31},  // 0x33 '3'
    {0x18, 0x14, 0x12, 0x7F, 0x10},  // 0x34 '4'
    {0x27, 0x45, 0x45, 0x45, 0x39},  // 0x35 '5'
    {0x3C, 0x4A, 0x49, 0x49, 0x30},  // 0x36 '6'
    {0x01, 0x71, 0x09, 0x05, 0x03},  // 0x37 '7'
    {0x36, 0x49, 0x49, 0x49, 0x36},  // 0x38 '8'
    {0x06, 0x49, 0x49, 0x29, 0x1E},  // 0x39 '9'
    {0x00, 0x36, 0x36, 0x00, 0x00},  // 0x3A ':'
    {0x00, 0x56, 0x36, 0x00, 0x00},  // 0x3B ';'
    {0x08, 0x14, 0x22, 0x41, 0x00},  // 0x3C '<'
    {0x14, 0x14, 0x14, 0x14, 0x14},  // 0x3D '='
    {0x00, 0x41, 0x22, 0x14, 0x08},  // 0x3E '>'
    {0x02, 0x01, 0x51, 0x09, 0x06},  // 0x3F '?'
    {0x32, 0x49, 0x79, 0x41, 0x3E},  // 0x40 '@'
    {0x7E, 0x11, 0x11, 0x11, 0x7E},  // 0x41 'A'
    {0x7F, 0x49, 0x49, 0x49, 0x36},  // 0x42 'B'
    {0x3E, 0x41, 0x41, 0x41, 0x22},  // 0x43 'C'
    {0x7F, 0x41, 0x41, 0x22, 0x1C},  // 0x44 'D'
    {0x7F, 0x49, 0x49, 0x49, 0x41},  // 0x45 'E'
    {0x7F, 0x09, 0x09, 0x09, 0x01},  // 0x46 'F'
    {0x3E, 0x41, 0x49, 0x49, 0x7A},  // 0x47 'G'
    {0x7F, 0x08, 0x08, 0x08, 0x7F},  // 0x48 'H'
    {0x00, 0x41, 0x7F, 0x41, 0x00},  // 0x49 'I'
    {0x20, 0x40, 0x41, 0x3F, 0x01},  // 0x4A 'J'
    {0x7F, 0x08, 0x14, 0x22, 0x41},  // 0x4B 'K'
    {0x7F, 0x40, 0x40, 0x40, 0x40},  // 0x4C 'L'
    {0x7F, 0x02, 0x0C, 0x02, 0x7F},  // 0x4D 'M'
    {0x7F, 0x04, 0x08, 0x10, 0x7F},  // 0x4E 'N'
    {0x3E, 0x41, 0x41, 0x41, 0x3E},  // 0x4F 'O'
    {0x7F, 0x09, 0x09, 0x09, 0x06},  // 0x50 'P'
    {0x3E, 0x41, 0x51, 0x21, 0x5E},  // 0x51 'Q'
    {0x7F, 0x09, 0x19, 0x29, 0x46},  // 0x52 'R'
    {0x46, 0x49, 0x49, 0x49, 0x31},  // 0x53 'S'
    {0x01, 0x01, 0x7F, 0x01, 0x01},  // 0x54 'T'
    {0x3F, 0x40, 0x40, 0x40, 0x3F},  // 0x55 'U'
    {0x1F, 0x20, 0x40, 0x20, 0x1F},  // 0x56 'V'
    {0x3F, 0x40, 0x38, 0x40, 0x3F},  // 0x57 'W'
    {0x63, 0x14, 0x08, 0x14, 0x63},  // 0x58 'X'
    {0x07, 0x08, 0x70, 0x08, 0x07},  // 0x59 'Y'
    {0x61, 0x51, 0x49, 0x45, 0x43},  // 0x5A 'Z'
    {0x00, 0x7F, 0x41, 0x41, 0x00},  // 0x5B '['
    {0x02, 0x04, 0x08, 0x10, 0x20},  // 0x5C '\'
    {0x00, 0x41, 0x41, 0x7F, 0x00},  // 0x5D ']'
    {0x04, 0x02, 0x01, 0x02, 0x04},  // 0x5E '^'
    {0x40, 0x40, 0x40, 0x40, 0x40},  // 0x5F '_'
    {0x00, 0x01, 0x02, 0x04, 0x00},  // 0x60 '`'
    {0x20, 0x54, 0x54, 0x54, 0x78},  // 0x61 'a'
    {0x7F, 0x48, 0x44, 0x44, 0x38},  // 0x62 'b'
    {0x38, 0x44, 0x44, 0x44, 0x20},  // 0x63 'c'
    {0x38, 0x44, 0x44, 0x48, 0x7F},  // 0x64 'd'
    {0x38, 0x54, 0x54, 0x54, 0x18},  // 0x65 'e'
    {0x08, 0x7E, 0x09, 0x01, 0x02},  // 0x66 'f'
    {0x0C, 0x52, 0x52, 0x52, 0x3E},  // 0x67 'g'
    {0x7F, 0x08, 0x04, 0x04, 0x78},  // 0x68 'h'
    {0x00, 0x44, 0x7D, 0x40, 0x00},  // 0x69 'i'
    {0x20, 0x40, 0x44, 0x3D, 0x00},  // 0x6A 'j'
    {0x7F, 0x10, 0x28, 0x44, 0x00},  // 0x6B 'k'
    {0x00, 0x41, 0x7F, 0x40, 0x00},  // 0x6C 'l'
    {0x7C, 0x04, 0x18, 0x04, 0x78},  // 0x6D 'm'
    {0x7C, 0x08, 0x04, 0x04, 0x78},  // 0x6E 'n'
    {0x38, 0x44, 0x44, 0x44, 0x38},  // 0x6F 'o'
    {0x7C, 0x14, 0x14, 0x14, 0x08},  // 0x70 'p'
    {0x08, 0x14, 0x14, 0x18, 0x7C},  // 0x71 'q'
    {0x7C, 0x08, 0x04, 0x04, 0x08},  // 0x72 'r'
    {0x48, 0x54, 0x54, 0x54, 0x20},  // 0x73 's'
    {0x04, 0x3F, 0x44, 0x40, 0x20},  // 0x74 't'
    {0x3C, 0x40, 0x40, 0x20, 0x7C},  // 0x75 'u'
    {0x1C, 0x20, 0x40, 0x20, 0x1C},  // 0x76 'v'
    {0x3C, 0x40, 0x30, 0x40, 0x3C},  // 0x77 'w'
    {0x44, 0x28, 0x10, 0x28, 0x44},  // 0x78 'x'
    {0x0C, 0x50, 0x50, 0x50, 0x3C},  // 0x79 'y'
    {0x44, 0x64, 0x54, 0x4C, 0x44},  // 0x7A 'z'
    {0x00, 0x08, 0x36, 0x41, 0x00},  // 0x7B '{'
    {0x00, 0x00, 0x7F, 0x00, 0x00},  // 0x7C '|'
    {0x00, 0x41, 0x36, 0x08, 0x00},  // 0x7D '}'
    {0x08, 0x04, 0x08, 0x10, 0x08},  // 0x7E '~'
};

const char* levelShortStr(const BatteryPackTelemetry& b) {
    if (!b.present) {
        return "--";
    }
    switch (b.level & 0x03u) {
        case 0u: return "LO";
        case 1u: return "MD";
        case 2u: return "HI";
        default: return "??";
    }
}

uint16_t packColorRgb565(const BatteryPackTelemetry& b) {
    if (!b.present) {
        return OsdColor::kLightGray;
    }
    switch (b.level & 0x03u) {
        case 0u: return OsdColor::kRed;
        case 1u: return OsdColor::kAmber;
        case 2u: return OsdColor::kGreen;
        default: return OsdColor::kWhite;
    }
}

void formatPackToken(char prefix,
                     const BatteryPackTelemetry& b,
                     bool compact,
                     char* out,
                     size_t cap) {
    if (!b.present) {
        std::snprintf(out, cap, "%c:--", prefix);
        return;
    }
    if (compact) {
        std::snprintf(out, cap, "%c:%s", prefix, levelShortStr(b));
        return;
    }
    if (b.millivolts > 0u) {
        const unsigned whole = b.millivolts / 1000u;
        const unsigned tenth = (b.millivolts % 1000u + 50u) / 100u;
        const unsigned adj_whole = whole + (tenth >= 10u ? 1u : 0u);
        const unsigned adj_tenth = tenth % 10u;
        std::snprintf(out, cap, "%c:%s %u.%uV", prefix, levelShortStr(b), adj_whole, adj_tenth);
    } else if (b.pct <= 100u) {
        std::snprintf(out, cap, "%c:%s %u%%", prefix, levelShortStr(b), static_cast<unsigned>(b.pct));
    } else {
        std::snprintf(out, cap, "%c:%s", prefix, levelShortStr(b));
    }
}

uint16_t armStateColor(const OsdRenderInput& in) {
    if (in.health.mode == OperatingMode::Maintenance || in.health.pairing_active) {
        return OsdColor::kCyan;
    }
    if (in.rx_anti_lurch_hold) {
        return OsdColor::kAmber;
    }
    if (in.health.armed && !in.health.failsafe_active) {
        return OsdColor::kGreen;
    }
    const bool fs_latch =
        in.health.failsafe_active &&
        (in.health.rf_linked || in.rx_ever_linked || in.health.role == BoardRole::Rx);
    return fs_latch ? OsdColor::kRed : OsdColor::kAmber;
}

// Maps a logical axis-aligned rectangle (lx, ly, lw, lh) into physical coordinates (px0, py0, pw, ph)
bool mapLogicalRectToPhysical(const DisplayGeometry& geom,
                              int16_t lx,
                              int16_t ly,
                              uint16_t lw,
                              uint16_t lh,
                              int32_t* out_px0,
                              int32_t* out_py0,
                              int32_t* out_px1,
                              int32_t* out_py1) {
    if (lw == 0u || lh == 0u || geom.phys_width == 0u || geom.phys_height == 0u) {
        return false;
    }

    int32_t x0 = lx;
    int32_t y0 = ly;
    int32_t x1 = static_cast<int32_t>(lx) + static_cast<int32_t>(lw) - 1;
    int32_t y1 = static_cast<int32_t>(ly) + static_cast<int32_t>(lh) - 1;

    if (x1 < 0 || y1 < 0 ||
        x0 >= static_cast<int32_t>(geom.logical_width) ||
        y0 >= static_cast<int32_t>(geom.logical_height)) {
        return false;
    }

    x0 = std::max<int32_t>(0, x0);
    y0 = std::max<int32_t>(0, y0);
    x1 = std::min<int32_t>(static_cast<int32_t>(geom.logical_width) - 1, x1);
    y1 = std::min<int32_t>(static_cast<int32_t>(geom.logical_height) - 1, y1);

    int32_t px_a = 0, py_a = 0, px_b = 0, py_b = 0;
    switch (geom.rotation & 0x03u) {
        case 0u:
            px_a = x0; py_a = y0;
            px_b = x1; py_b = y1;
            break;
        case 1u:
            px_a = static_cast<int32_t>(geom.phys_width) - 1 - y1;
            px_b = static_cast<int32_t>(geom.phys_width) - 1 - y0;
            py_a = x0;
            py_b = x1;
            break;
        case 2u:
            px_a = static_cast<int32_t>(geom.phys_width) - 1 - x1;
            px_b = static_cast<int32_t>(geom.phys_width) - 1 - x0;
            py_a = static_cast<int32_t>(geom.phys_height) - 1 - y1;
            py_b = static_cast<int32_t>(geom.phys_height) - 1 - y0;
            break;
        case 3u:
            px_a = y0;
            px_b = y1;
            py_a = static_cast<int32_t>(geom.phys_height) - 1 - x1;
            py_b = static_cast<int32_t>(geom.phys_height) - 1 - x0;
            break;
    }

    *out_px0 = std::min(px_a, px_b);
    *out_px1 = std::max(px_a, px_b);
    *out_py0 = std::min(py_a, py_b);
    *out_py1 = std::max(py_a, py_b);
    return true;
}

void setOledPixelRaw(const DisplayGeometry& geom,
                     uint8_t* pages,
                     uint16_t px,
                     uint16_t py,
                     bool lit) {
    if (px >= geom.phys_width || py >= geom.phys_height) {
        return;
    }
    const size_t idx = (static_cast<size_t>(py >> 3u) * geom.phys_width) + px;
    const uint8_t mask = static_cast<uint8_t>(1u << (py & 0x07u));
    if (lit) {
        pages[idx] = static_cast<uint8_t>(pages[idx] | mask);
    } else {
        pages[idx] = static_cast<uint8_t>(pages[idx] & static_cast<uint8_t>(~mask));
    }
}

}  // namespace

const uint8_t* getFont5x7Glyph(char c) {
    const unsigned char uc = static_cast<unsigned char>(c);
    if (uc < 0x20u || uc > 0x7Eu) {
        return kFont5x7['?' - 0x20];
    }
    return kFont5x7[uc - 0x20u];
}

DisplayGeometry getDisplayGeometry(DisplayType type, uint8_t rotation) {
    DisplayGeometry g{};
    g.type = type;
    g.rotation = static_cast<uint8_t>(rotation & 0x03u);

    switch (type) {
        case DisplayType::None:
            return g;
        case DisplayType::I2cOled128x32:
            g.phys_width = 128u;
            g.phys_height = 32u;
            g.is_oled = true;
            break;
        case DisplayType::I2cOled128x64:
            g.phys_width = 128u;
            g.phys_height = 64u;
            g.is_oled = true;
            break;
        case DisplayType::SpiTft160x80:
            g.phys_width = 160u;
            g.phys_height = 80u;
            g.is_color_tft = true;
            break;
        case DisplayType::SpiTft240x240:
            g.phys_width = 240u;
            g.phys_height = 240u;
            g.is_color_tft = true;
            break;
    }

    if ((g.rotation & 0x01u) != 0u) {
        g.logical_width = g.phys_height;
        g.logical_height = g.phys_width;
    } else {
        g.logical_width = g.phys_width;
        g.logical_height = g.phys_height;
    }
    return g;
}

bool mapLogicalToPhysicalPixel(const DisplayGeometry& geom,
                               int16_t lx,
                               int16_t ly,
                               uint16_t* out_px,
                               uint16_t* out_py) {
    if (out_px == nullptr || out_py == nullptr ||
        lx < 0 || ly < 0 ||
        lx >= static_cast<int16_t>(geom.logical_width) ||
        ly >= static_cast<int16_t>(geom.logical_height)) {
        return false;
    }

    switch (geom.rotation & 0x03u) {
        case 0u:
            *out_px = static_cast<uint16_t>(lx);
            *out_py = static_cast<uint16_t>(ly);
            return true;
        case 1u:
            *out_px = static_cast<uint16_t>(geom.phys_width - 1u - static_cast<uint16_t>(ly));
            *out_py = static_cast<uint16_t>(lx);
            return true;
        case 2u:
            *out_px = static_cast<uint16_t>(geom.phys_width - 1u - static_cast<uint16_t>(lx));
            *out_py = static_cast<uint16_t>(geom.phys_height - 1u - static_cast<uint16_t>(ly));
            return true;
        case 3u:
            *out_px = static_cast<uint16_t>(ly);
            *out_py = static_cast<uint16_t>(geom.phys_height - 1u - static_cast<uint16_t>(lx));
            return true;
    }
    return false;
}

void formatOsdWidget(OsdWidgetId widget,
                     const OsdRenderInput& in,
                     char* out_buf,
                     size_t out_cap,
                     bool compact) {
    if (out_buf == nullptr || out_cap == 0u) {
        return;
    }
    out_buf[0] = '\0';

    const SystemHealthState& h = in.health;
    const DroidTelemetryState& t = h.telemetry;

    switch (widget) {
        case OsdWidgetId::RfLq:
            if (h.rf_linked) {
                std::snprintf(out_buf, out_cap, compact ? "LQ%3u%%" : "LQ %3u%%",
                              static_cast<unsigned>(std::min<uint8_t>(h.rf_lq_pct, 100u)));
            } else {
                std::snprintf(out_buf, out_cap, "%s", compact ? "LQ --%" : "LQ  --%");
            }
            return;

        case OsdWidgetId::RfRssi:
            if (h.rf_linked) {
                std::snprintf(out_buf, out_cap, compact ? "%ddB" : "%ddBm",
                              static_cast<int>(h.rf_rssi_dbm));
            } else {
                std::snprintf(out_buf, out_cap, "%s", compact ? "---dB" : "---dBm");
            }
            return;

        case OsdWidgetId::ArmState:
            if (h.mode == OperatingMode::Maintenance) {
                std::snprintf(out_buf, out_cap, "%s", "MAINT");
            } else if (h.pairing_active) {
                std::snprintf(out_buf, out_cap, "%s", "PAIR");
            } else if (in.rx_anti_lurch_hold) {
                std::snprintf(out_buf, out_cap, "%s", "HOLD");
            } else if (h.armed && !h.failsafe_active) {
                std::snprintf(out_buf, out_cap, "%s", "ARMED");
            } else if (h.failsafe_active &&
                       (h.rf_linked || in.rx_ever_linked || h.role == BoardRole::Rx)) {
                std::snprintf(out_buf, out_cap, "%s", "FAILSAFE");
            } else {
                std::snprintf(out_buf, out_cap, "%s", "DISARM");
            }
            return;

        case OsdWidgetId::BatPad:
            if (h.gamepad.battery_pct <= 100u) {
                std::snprintf(out_buf, out_cap, "PAD %u%%",
                              static_cast<unsigned>(h.gamepad.battery_pct));
            } else {
                std::snprintf(out_buf, out_cap, "%s", "PAD --%");
            }
            return;

        case OsdWidgetId::BatLite:
            if (h.power_rail_mv >= 1000u) {
                const unsigned whole = h.power_rail_mv / 1000u;
                const unsigned hund = (h.power_rail_mv % 1000u + 5u) / 10u;
                const unsigned adj_w = whole + (hund >= 100u ? 1u : 0u);
                const unsigned adj_h = hund % 100u;
                std::snprintf(out_buf, out_cap, "LITE %u.%02uV", adj_w, adj_h);
            } else {
                std::snprintf(out_buf, out_cap, "%s", "LITE USB");
            }
            return;

        case OsdWidgetId::RxVin: {
            const uint16_t vin_mv = (h.role == BoardRole::Rx && h.power_rail_mv > 0u)
                                        ? h.power_rail_mv
                                        : t.rx_vin_mv;
            if (vin_mv >= 1000u) {
                const unsigned whole = vin_mv / 1000u;
                const unsigned tenth = (vin_mv % 1000u + 50u) / 100u;
                const unsigned adj_w = whole + (tenth >= 10u ? 1u : 0u);
                const unsigned adj_t = tenth % 10u;
                std::snprintf(out_buf, out_cap, "VIN %u.%uV", adj_w, adj_t);
            } else {
                std::snprintf(out_buf, out_cap, "%s", "VIN USB");
            }
            return;
        }

        case OsdWidgetId::RxBuses:
            if (in.can_kbps >= 1000u) {
                std::snprintf(out_buf, out_cap, "%s", "CAN 1000k");
            } else {
                std::snprintf(out_buf, out_cap, "CAN %uk", static_cast<unsigned>(in.can_kbps));
            }
            return;

        case OsdWidgetId::BatDroidL:
            formatPackToken('L', t.battery_left, compact, out_buf, out_cap);
            return;

        case OsdWidgetId::BatDroidR:
            formatPackToken('R', t.battery_right, compact, out_buf, out_cap);
            return;

        case OsdWidgetId::BatDroidDome:
            formatPackToken('D', t.battery_dome, compact, out_buf, out_cap);
            return;

        case OsdWidgetId::CanBoards: {
            const char labels[5] = {'K', 'F', 'D', 'M', 'R'};
            char slots[5];
            for (int i = 0; i < 5; ++i) {
                slots[i] = ((t.online_boards_mask & (1u << i)) != 0u) ? labels[i] : '-';
            }
            if (compact) {
                std::snprintf(out_buf, out_cap, "CAN %c%c%c%c%c",
                              slots[0], slots[1], slots[2], slots[3], slots[4]);
            } else {
                std::snprintf(out_buf, out_cap, "CAN %c %c %c %c %c",
                              slots[0], slots[1], slots[2], slots[3], slots[4]);
            }
            return;
        }

        case OsdWidgetId::ActiveFx:
            if (t.active_effect_id != 0u) {
                std::snprintf(out_buf, out_cap, "FX #%u", static_cast<unsigned>(t.active_effect_id));
            } else {
                std::snprintf(out_buf, out_cap, "%s", compact ? "IDLE" : "FX IDLE");
            }
            return;

        case OsdWidgetId::ActiveSound:
            if (!t.sound_playing) {
                std::snprintf(out_buf, out_cap, "%s", compact ? "SND --" : "SND --");
            } else if (t.sound_bank > 0u) {
                std::snprintf(out_buf, out_cap, "SND B%u #%u",
                              static_cast<unsigned>(t.sound_bank),
                              static_cast<unsigned>(t.sound_track));
            } else {
                std::snprintf(out_buf, out_cap, "SND #%u", static_cast<unsigned>(t.sound_track));
            }
            return;
    }
}

void OsdScene::addRect(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t rgb565, bool mono_on) {
    if (count >= kMaxCmds || w == 0u || h == 0u) {
        return;
    }
    OsdDrawCmd& c = cmds[count++];
    c = OsdDrawCmd{};
    c.kind = OsdDrawCmd::Kind::FillRect;
    c.x = x;
    c.y = y;
    c.w = w;
    c.h = h;
    c.fg_rgb565 = rgb565;
    c.mono_fill = mono_on;
}

void OsdScene::addText(int16_t x,
                       int16_t y,
                       uint8_t scale,
                       uint16_t fg_rgb565,
                       uint16_t bg_rgb565,
                       bool mono_invert,
                       const char* str) {
    if (count >= kMaxCmds || str == nullptr || str[0] == '\0') {
        return;
    }
    OsdDrawCmd& c = cmds[count++];
    c = OsdDrawCmd{};
    c.kind = OsdDrawCmd::Kind::Text;
    c.x = x;
    c.y = y;
    c.scale = (scale == 0u) ? 1u : scale;
    c.fg_rgb565 = fg_rgb565;
    c.bg_rgb565 = bg_rgb565;
    c.mono_invert = mono_invert;
    std::snprintf(c.text, sizeof(c.text), "%s", str);
    const size_t n = std::strlen(c.text);
    c.w = static_cast<uint16_t>(n * 6u * c.scale);
    c.h = static_cast<uint16_t>(7u * c.scale);
}

void buildDiagnosticOsdScene(const DisplayGeometry& geom,
                             const OsdRenderInput& in,
                             OsdScene* out_scene) {
    if (out_scene == nullptr) {
        return;
    }
    *out_scene = OsdScene{};
    out_scene->geom = geom;
    if (geom.type == DisplayType::None || geom.logical_width == 0u || geom.logical_height == 0u) {
        return;
    }

    const bool is_rx = (in.health.role == BoardRole::Rx);
    const uint16_t state_col = armStateColor(in);

    char w_lq[16] = {};
    char w_rssi[16] = {};
    char w_arm[16] = {};
    char w_pwr_a[20] = {};
    char w_pwr_b[20] = {};
    char w_bat_l[20] = {};
    char w_bat_r[20] = {};
    char w_can[20] = {};
    char w_fx[20] = {};
    char w_snd[20] = {};

    const bool compact = (geom.logical_width <= 128u);
    formatOsdWidget(OsdWidgetId::RfLq, in, w_lq, sizeof(w_lq), compact);
    formatOsdWidget(OsdWidgetId::RfRssi, in, w_rssi, sizeof(w_rssi), compact);
    formatOsdWidget(OsdWidgetId::ArmState, in, w_arm, sizeof(w_arm), compact);
    if (is_rx) {
        formatOsdWidget(OsdWidgetId::RxVin, in, w_pwr_a, sizeof(w_pwr_a), compact);
        formatOsdWidget(OsdWidgetId::RxBuses, in, w_pwr_b, sizeof(w_pwr_b), compact);
    } else {
        formatOsdWidget(OsdWidgetId::BatPad, in, w_pwr_a, sizeof(w_pwr_a), compact);
        formatOsdWidget(OsdWidgetId::BatLite, in, w_pwr_b, sizeof(w_pwr_b), compact);
    }
    formatOsdWidget(OsdWidgetId::BatDroidL, in, w_bat_l, sizeof(w_bat_l), compact);
    formatOsdWidget(OsdWidgetId::BatDroidR, in, w_bat_r, sizeof(w_bat_r), compact);
    formatOsdWidget(OsdWidgetId::CanBoards, in, w_can, sizeof(w_can), compact);
    formatOsdWidget(OsdWidgetId::ActiveFx, in, w_fx, sizeof(w_fx), compact);
    formatOsdWidget(OsdWidgetId::ActiveSound, in, w_snd, sizeof(w_snd), compact);

    // 1. Portrait Narrow Layout (rotated 90/270 on rectangular panels: 32x128, 64x128, 80x160)
    if (geom.logical_width < 100u) {
        out_scene->addText(0, 0, 1, state_col, OsdColor::kBlack, false, w_arm);
        out_scene->addText(0, 10, 1, OsdColor::kCyan, OsdColor::kBlack, false, w_lq);
        out_scene->addText(0, 20, 1, OsdColor::kLightGray, OsdColor::kBlack, false, w_rssi);
        out_scene->addText(0, 32, 1, OsdColor::kWhite, OsdColor::kBlack, false, w_pwr_a);
        out_scene->addText(0, 42, 1, OsdColor::kWhite, OsdColor::kBlack, false, w_pwr_b);
        out_scene->addText(0, 54, 1, packColorRgb565(in.health.telemetry.battery_left),
                           OsdColor::kBlack, false, w_bat_l);
        out_scene->addText(0, 64, 1, packColorRgb565(in.health.telemetry.battery_right),
                           OsdColor::kBlack, false, w_bat_r);
        out_scene->addText(0, 76, 1, OsdColor::kCyan, OsdColor::kBlack, false, w_can + 4);  // "KFDMR"
        out_scene->addText(0, 88, 1, OsdColor::kAmber, OsdColor::kBlack, false, w_fx);
        out_scene->addText(0, 98, 1, OsdColor::kWhite, OsdColor::kBlack, false, w_snd);
        return;
    }

    // 2. Compact 4-Row Layout (128x32 OLED)
    if (geom.logical_height <= 32u) {
        char line0[64] = {};
        char line1[64] = {};
        char line2[64] = {};
        char line3[64] = {};
        std::snprintf(line0, sizeof(line0), "%s %s %s", w_lq, w_rssi, w_arm);
        std::snprintf(line1, sizeof(line1), "%s %s", w_pwr_a, w_pwr_b);
        std::snprintf(line2, sizeof(line2), "%s %s %s", w_bat_l, w_bat_r, w_can + 4);
        std::snprintf(line3, sizeof(line3), "%s %s", w_fx, w_snd);

        out_scene->addText(0, 0, 1, state_col, OsdColor::kBlack, false, line0);
        out_scene->addText(0, 8, 1, OsdColor::kWhite, OsdColor::kBlack, false, line1);
        out_scene->addText(0, 16, 1, OsdColor::kWhite, OsdColor::kBlack, false, line2);
        out_scene->addText(0, 24, 1, OsdColor::kCyan, OsdColor::kBlack, false, line3);
        return;
    }

    // 3. 128x64 OLED Multi-Row Diagnostic Layout
    if (geom.logical_width <= 128u) {
        out_scene->addRect(0, 0, geom.logical_width, 9u, OsdColor::kDarkSlate, /*mono_on=*/true);
        out_scene->addText(2, 1, 1, OsdColor::kCyan, OsdColor::kDarkSlate, /*mono_invert=*/true,
                           is_rx ? "R2MOTE RX" : "R2MOTE LITE");
        const int16_t arm_x = static_cast<int16_t>(
            geom.logical_width - static_cast<uint16_t>(std::strlen(w_arm) * 6u) - 2u);
        out_scene->addText(arm_x, 1, 1, state_col, OsdColor::kDarkSlate, /*mono_invert=*/true, w_arm);

        char rf_line[64] = {};
        char pwr_line[64] = {};
        char bat_line[64] = {};
        std::snprintf(rf_line, sizeof(rf_line), "%s  %s", w_lq, w_rssi);
        std::snprintf(pwr_line, sizeof(pwr_line), "%s %s", w_pwr_a, w_pwr_b);
        std::snprintf(bat_line, sizeof(bat_line), "DROID %s  %s", w_bat_l, w_bat_r);

        out_scene->addText(0, 12, 1, OsdColor::kWhite, OsdColor::kBlack, false, rf_line);
        out_scene->addText(0, 21, 1, OsdColor::kWhite, OsdColor::kBlack, false, pwr_line);
        out_scene->addText(0, 30, 1, OsdColor::kWhite, OsdColor::kBlack, false, bat_line);
        out_scene->addText(0, 39, 1, OsdColor::kCyan, OsdColor::kBlack, false, w_can);
        out_scene->addText(0, 48, 1, OsdColor::kAmber, OsdColor::kBlack, false, w_fx);
        out_scene->addText(0, 56, 1, OsdColor::kWhite, OsdColor::kBlack, false, w_snd);
        return;
    }

    // 4. 160x80 ST7735S RGB565 IPS Landscape Layout
    if (geom.logical_height <= 96u) {
        out_scene->addRect(0, 0, geom.logical_width, 13u, OsdColor::kDarkSlate, true);
        out_scene->addText(3, 3, 1, OsdColor::kCyan, OsdColor::kDarkSlate, true,
                           is_rx ? "R2MOTE RX" : "R2MOTE LITE");
        const int16_t arm_x = static_cast<int16_t>(
            geom.logical_width - static_cast<uint16_t>(std::strlen(w_arm) * 6u) - 3u);
        out_scene->addText(arm_x, 3, 1, state_col, OsdColor::kDarkSlate, true, w_arm);

        out_scene->addText(3, 17, 1, OsdColor::kWhite, OsdColor::kBlack, false, w_lq);
        out_scene->addText(82, 17, 1, OsdColor::kLightGray, OsdColor::kBlack, false, w_rssi);

        out_scene->addText(3, 29, 1, OsdColor::kWhite, OsdColor::kBlack, false, w_pwr_a);
        out_scene->addText(82, 29, 1, OsdColor::kCyan, OsdColor::kBlack, false, w_pwr_b);

        out_scene->addText(3, 41, 1, packColorRgb565(in.health.telemetry.battery_left),
                           OsdColor::kBlack, false, w_bat_l);
        out_scene->addText(82, 41, 1, packColorRgb565(in.health.telemetry.battery_right),
                           OsdColor::kBlack, false, w_bat_r);

        out_scene->addText(3, 54, 1, OsdColor::kLightGray, OsdColor::kBlack, false, w_can);

        out_scene->addText(3, 67, 1, OsdColor::kAmber, OsdColor::kBlack, false, w_fx);
        out_scene->addText(66, 67, 1, OsdColor::kWhite, OsdColor::kBlack, false, w_snd);
        return;
    }

    // 5. 240x240 ST7789 RGB565 High-Visibility Dashboard Layout (1x & 2x crisp typography)
    out_scene->addRect(0, 0, geom.logical_width, 28u, OsdColor::kDarkSlate, true);
    out_scene->addText(8, 7, 2, OsdColor::kCyan, OsdColor::kDarkSlate, true,
                       is_rx ? "R2MOTE RX" : "R2MOTE TX");

    // Status banner bar
    out_scene->addRect(0, 32, geom.logical_width, 24u, state_col, true);
    const int16_t badge_x = static_cast<int16_t>(
        (geom.logical_width - static_cast<uint16_t>(std::strlen(w_arm) * 12u)) / 2u);
    out_scene->addText(std::max<int16_t>(4, badge_x), 37, 2, OsdColor::kBlack, state_col, true, w_arm);

    // RF Link Quality & RSSI
    out_scene->addText(8, 66, 2, OsdColor::kWhite, OsdColor::kBlack, false, w_lq);
    out_scene->addText(128, 66, 2, OsdColor::kLightGray, OsdColor::kBlack, false, w_rssi);
    out_scene->addRect(8, 88, geom.logical_width - 16u, 2u, OsdColor::kDivider, true);

    // Operator / RX Rail Power
    out_scene->addText(8, 98, 1, OsdColor::kCyan, OsdColor::kBlack, false,
                       is_rx ? "RX POWER & CAN BUS" : "OPERATOR POWER");
    out_scene->addText(8, 112, 2, OsdColor::kWhite, OsdColor::kBlack, false, w_pwr_a);
    out_scene->addText(8, 132, 1, OsdColor::kLightGray, OsdColor::kBlack, false, w_pwr_b);
    out_scene->addRect(8, 146, geom.logical_width - 16u, 2u, OsdColor::kDivider, true);

    // Droid Batteries & CAN Nodes
    out_scene->addText(8, 154, 1, packColorRgb565(in.health.telemetry.battery_left),
                       OsdColor::kBlack, false, w_bat_l);
    out_scene->addText(124, 154, 1, packColorRgb565(in.health.telemetry.battery_right),
                       OsdColor::kBlack, false, w_bat_r);
    out_scene->addText(8, 170, 2, OsdColor::kCyan, OsdColor::kBlack, false, w_can);
    out_scene->addRect(8, 192, geom.logical_width - 16u, 2u, OsdColor::kDivider, true);

    // Active FX & Sound
    out_scene->addText(8, 202, 2, OsdColor::kAmber, OsdColor::kBlack, false, w_fx);
    out_scene->addText(8, 222, 1, OsdColor::kWhite, OsdColor::kBlack, false, w_snd);
}

size_t rasterizeSceneToOledPageBuffer(const OsdScene& scene,
                                      uint8_t* out_pages,
                                      size_t out_cap) {
    const DisplayGeometry& g = scene.geom;
    if (!g.is_oled || out_pages == nullptr || g.phys_width == 0u || (g.phys_height % 8u) != 0u) {
        return 0u;
    }
    const size_t needed = static_cast<size_t>(g.phys_width) * (g.phys_height / 8u);
    if (out_cap < needed) {
        return 0u;
    }
    std::memset(out_pages, 0, needed);

    for (size_t i = 0; i < scene.count; ++i) {
        const OsdDrawCmd& cmd = scene.cmds[i];
        if (cmd.kind == OsdDrawCmd::Kind::FillRect) {
            int32_t px0 = 0, py0 = 0, px1 = 0, py1 = 0;
            if (mapLogicalRectToPhysical(g, cmd.x, cmd.y, cmd.w, cmd.h, &px0, &py0, &px1, &py1)) {
                for (int32_t py = py0; py <= py1; ++py) {
                    for (int32_t px = px0; px <= px1; ++px) {
                        setOledPixelRaw(g, out_pages,
                                        static_cast<uint16_t>(px),
                                        static_cast<uint16_t>(py),
                                        cmd.mono_fill);
                    }
                }
            }
            continue;
        }

        // Text command
        const uint8_t sc = cmd.scale;
        int16_t cur_x = cmd.x;
        for (const char* p = cmd.text; *p != '\0'; ++p) {
            const uint8_t* glyph = getFont5x7Glyph(*p);
            for (uint8_t col = 0; col < 5u; ++col) {
                const uint8_t bits = glyph[col];
                for (uint8_t row = 0; row < 7u; ++row) {
                    const bool fg_hit = ((bits >> row) & 0x01u) != 0u;
                    if (!fg_hit && !cmd.mono_invert) {
                        continue;
                    }
                    const bool pixel_lit = cmd.mono_invert ? !fg_hit : true;
                    for (uint8_t dy = 0; dy < sc; ++dy) {
                        for (uint8_t dx = 0; dx < sc; ++dx) {
                            uint16_t px = 0, py = 0;
                            if (mapLogicalToPhysicalPixel(
                                    g,
                                    static_cast<int16_t>(cur_x + col * sc + dx),
                                    static_cast<int16_t>(cmd.y + row * sc + dy),
                                    &px, &py)) {
                                setOledPixelRaw(g, out_pages, px, py, pixel_lit);
                            }
                        }
                    }
                }
            }
            cur_x = static_cast<int16_t>(cur_x + 6 * sc);
        }
    }
    return needed;
}

bool readOledPagePixel(const DisplayGeometry& geom,
                       const uint8_t* pages,
                       uint16_t px,
                       uint16_t py) {
    if (pages == nullptr || px >= geom.phys_width || py >= geom.phys_height) {
        return false;
    }
    const size_t idx = (static_cast<size_t>(py >> 3u) * geom.phys_width) + px;
    return (pages[idx] & static_cast<uint8_t>(1u << (py & 0x07u))) != 0u;
}

void rasterizeSceneToRgb565Band(const OsdScene& scene,
                                uint16_t py_start,
                                uint16_t band_h,
                                uint16_t* out_pixels,
                                bool big_endian) {
    const DisplayGeometry& g = scene.geom;
    if (out_pixels == nullptr || band_h == 0u || g.phys_width == 0u || py_start >= g.phys_height) {
        return;
    }

    const int32_t band_y0 = static_cast<int32_t>(py_start);
    const int32_t band_y1 = std::min<int32_t>(
        static_cast<int32_t>(g.phys_height) - 1,
        band_y0 + static_cast<int32_t>(band_h) - 1);
    const size_t total_px = static_cast<size_t>(g.phys_width) * static_cast<size_t>(band_h);

    const auto encodeCol = [big_endian](uint16_t c) -> uint16_t {
        return big_endian ? OsdColor::toBigEndian16(c) : c;
    };

    const uint16_t bg_encoded = encodeCol(OsdColor::kBlack);
    std::fill(out_pixels, out_pixels + total_px, bg_encoded);

    for (size_t i = 0; i < scene.count; ++i) {
        const OsdDrawCmd& cmd = scene.cmds[i];
        int32_t rx0 = 0, ry0 = 0, rx1 = 0, ry1 = 0;
        if (!mapLogicalRectToPhysical(g, cmd.x, cmd.y, cmd.w, cmd.h, &rx0, &ry0, &rx1, &ry1)) {
            continue;
        }
        if (ry1 < band_y0 || ry0 > band_y1) {
            continue;  // Entire command outside this physical scanline band
        }

        if (cmd.kind == OsdDrawCmd::Kind::FillRect) {
            const uint16_t col = encodeCol(cmd.fg_rgb565);
            const int32_t cy0 = std::max(ry0, band_y0);
            const int32_t cy1 = std::min(ry1, band_y1);
            for (int32_t py = cy0; py <= cy1; ++py) {
                uint16_t* row_ptr = out_pixels + static_cast<size_t>(py - band_y0) * g.phys_width;
                for (int32_t px = rx0; px <= rx1; ++px) {
                    row_ptr[px] = col;
                }
            }
            continue;
        }

        // Text command intersecting this band
        const uint8_t sc = cmd.scale;
        const uint16_t fg_col = encodeCol(cmd.fg_rgb565);
        int16_t cur_x = cmd.x;
        for (const char* p = cmd.text; *p != '\0'; ++p) {
            int32_t gx0 = 0, gy0 = 0, gx1 = 0, gy1 = 0;
            if (mapLogicalRectToPhysical(g, cur_x, cmd.y,
                                         static_cast<uint16_t>(5u * sc),
                                         static_cast<uint16_t>(7u * sc),
                                         &gx0, &gy0, &gx1, &gy1) &&
                !(gy1 < band_y0 || gy0 > band_y1)) {
                const uint8_t* glyph = getFont5x7Glyph(*p);
                for (uint8_t col = 0; col < 5u; ++col) {
                    const uint8_t bits = glyph[col];
                    if (bits == 0u) {
                        continue;
                    }
                    for (uint8_t row = 0; row < 7u; ++row) {
                        if (((bits >> row) & 0x01u) == 0u) {
                            continue;
                        }
                        for (uint8_t dy = 0; dy < sc; ++dy) {
                            for (uint8_t dx = 0; dx < sc; ++dx) {
                                uint16_t px = 0, py = 0;
                                if (mapLogicalToPhysicalPixel(
                                        g,
                                        static_cast<int16_t>(cur_x + col * sc + dx),
                                        static_cast<int16_t>(cmd.y + row * sc + dy),
                                        &px, &py)) {
                                    if (static_cast<int32_t>(py) >= band_y0 &&
                                        static_cast<int32_t>(py) <= band_y1) {
                                        out_pixels[static_cast<size_t>(py - band_y0) * g.phys_width + px] = fg_col;
                                    }
                                }
                            }
                        }
                    }
                }
            }
            cur_x = static_cast<int16_t>(cur_x + 6 * sc);
        }
    }
}

// ---------------------------------------------------------------------------
// Burn-In Dim / Sleep / Wake Power State Machine
// ---------------------------------------------------------------------------

uint8_t OsdBurnInController::computeAlarmMask(const OsdRenderInput& in) {
    const DroidTelemetryState& t = in.health.telemetry;
    uint8_t m = static_cast<uint8_t>((t.status_flags >> 3u) & 0x03u);
    if (t.battery_left.present && (t.battery_left.level & 0x03u) == 0u)  m |= 0x04u;
    if (t.battery_right.present && (t.battery_right.level & 0x03u) == 0u) m |= 0x08u;
    if (t.battery_dome.present && (t.battery_dome.level & 0x03u) == 0u)  m |= 0x10u;
    if ((t.status_flags & 0x02u) != 0u)                                  m |= 0x20u;
    return m;
}

void OsdBurnInController::reset(uint32_t now_ms) {
    synced_ = false;
    last_activity_ms_ = now_ms;
    state_ = OsdPowerState::Active;
}

void OsdBurnInController::forceWake(uint32_t now_ms) {
    last_activity_ms_ = now_ms;
    state_ = OsdPowerState::Active;
}

OsdPowerState OsdBurnInController::update(uint32_t now_ms,
                                          const R2MoteConfig& cfg,
                                          const OsdRenderInput& input,
                                          bool* out_woke_up) {
    if (out_woke_up != nullptr) {
        *out_woke_up = false;
    }

    const SystemHealthState& h = input.health;
    const DroidTelemetryState& t = h.telemetry;
    const uint8_t cur_alarm = computeAlarmMask(input);

    if (!synced_) {
        synced_ = true;
        last_activity_ms_ = now_ms;
        prev_mode_ = h.mode;
        prev_rf_linked_ = h.rf_linked;
        prev_armed_ = h.armed;
        prev_failsafe_ = h.failsafe_active;
        prev_pairing_ = h.pairing_active;
        prev_btn_bind_ = h.btn_bind_wifi_pressed;
        prev_btn_pair_ = h.btn_pair_pressed;
        prev_pad_buttons_ = h.gamepad.buttons;
        prev_alarm_mask_ = cur_alarm;
        prev_boards_mask_ = t.online_boards_mask;
        prev_fx_seq_ = t.fx_seq;
        prev_sound_seq_ = t.sound_seq;
        prev_rumble_seq_ = t.rumble_seq;
        state_ = OsdPowerState::Active;
        return state_;
    }

    const bool button_event =
        (h.btn_bind_wifi_pressed && !prev_btn_bind_) ||
        (h.btn_pair_pressed && !prev_btn_pair_) ||
        (h.gamepad.clicked_buttons != 0u) ||
        (static_cast<uint16_t>(h.gamepad.buttons & static_cast<uint16_t>(~prev_pad_buttons_)) != 0u);

    const bool link_or_mode_transition =
        (h.mode != prev_mode_) ||
        (h.rf_linked != prev_rf_linked_) ||
        (h.armed != prev_armed_) ||
        (h.failsafe_active != prev_failsafe_) ||
        (h.pairing_active != prev_pairing_);

    const bool alarm_or_can_drop =
        (static_cast<uint8_t>(cur_alarm & static_cast<uint8_t>(~prev_alarm_mask_)) != 0u) ||
        (static_cast<uint16_t>(prev_boards_mask_ & static_cast<uint16_t>(~t.online_boards_mask)) != 0u);

    const bool seq_increment =
        (t.fx_seq != prev_fx_seq_) ||
        (t.sound_seq != prev_sound_seq_) ||
        (t.rumble_seq != prev_rumble_seq_);

    prev_mode_ = h.mode;
    prev_rf_linked_ = h.rf_linked;
    prev_armed_ = h.armed;
    prev_failsafe_ = h.failsafe_active;
    prev_pairing_ = h.pairing_active;
    prev_btn_bind_ = h.btn_bind_wifi_pressed;
    prev_btn_pair_ = h.btn_pair_pressed;
    prev_pad_buttons_ = h.gamepad.buttons;
    prev_alarm_mask_ = cur_alarm;
    prev_boards_mask_ = t.online_boards_mask;
    prev_fx_seq_ = t.fx_seq;
    prev_sound_seq_ = t.sound_seq;
    prev_rumble_seq_ = t.rumble_seq;

    const OsdPowerState prev_state = state_;
    if (button_event || link_or_mode_transition || alarm_or_can_drop || seq_increment) {
        last_activity_ms_ = now_ms;
        state_ = OsdPowerState::Active;
        if (out_woke_up != nullptr && prev_state != OsdPowerState::Active) {
            *out_woke_up = true;
        }
        return state_;
    }

    if (cfg.disp_sleep_s == 0u) {
        state_ = OsdPowerState::Active;
        return state_;
    }

    const uint32_t sleep_ms = static_cast<uint32_t>(cfg.disp_sleep_s) * 1000u;
    const uint32_t dim_ms = sleep_ms / 2u;
    const uint32_t idle_ms = static_cast<uint32_t>(now_ms - last_activity_ms_);

    if (idle_ms >= sleep_ms) {
        state_ = OsdPowerState::Sleeping;
    } else if (idle_ms >= dim_ms) {
        state_ = OsdPowerState::Dimmed;
    } else {
        state_ = OsdPowerState::Active;
    }
    return state_;
}

uint8_t OsdBurnInController::effectiveScalePct() const {
    switch (state_) {
        case OsdPowerState::Active:
            return 100u;
        case OsdPowerState::Dimmed:
            return kDimmedScalePct;
        case OsdPowerState::Sleeping:
            return 0u;
    }
    return 100u;
}

uint8_t OsdBurnInController::effectiveBrightness(const R2MoteConfig& cfg) const {
    if (state_ == OsdPowerState::Sleeping || cfg.disp_bright == 0u) {
        return 0u;
    }
    if (state_ == OsdPowerState::Active) {
        return cfg.disp_bright;
    }
    // Dimmed: 15% of full scale (38/255), capped below cfg.disp_bright when disp_bright is small
    const uint8_t scaled = static_cast<uint8_t>(
        (static_cast<uint32_t>(cfg.disp_bright) * kDimmedScalePct + 50u) / 100u);
    return std::max<uint8_t>(1u, scaled);
}

}  // namespace r2mote
