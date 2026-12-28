#pragma once

#include <cstddef>
#include <cstdint>

#include "r2mote_nvs.h"
#include "r2mote_types.h"

// Shared Portable Diagnostic OSD Engine, ADR 0005 Widget Catalog, & Burn-In State Machine
// Across Both R2Mote Lite and R2Mote RX (Issue #16 — ADR 0004, ADR 0005, ADR 0007)
//
// Zero-Idle-RAM Guarantee:
//   Contains ZERO static framebuffers in .bss/.data. When cfg.disp_type == 0 (DisplayType::None),
//   0 B of heap/RAM is allocated and display GPIOs remain completely idle.

namespace r2mote {

// ADR 0005 Unified OSD Widget Identifiers (structured for Tier 1 built-in layout & Tier 2 editor)
enum class OsdWidgetId : uint8_t {
    RfLq         = 0,   // RF_LQ        ("LQ 98%" / "LQ --%")
    RfRssi       = 1,   // RF_RSSI      ("-48dBm" / "---dBm")
    ArmState     = 2,   // ARM_STATE    ("ARMED" / "DISARM" / "FAILSAFE" / "HOLD" / "PAIR" / "MAINT")
    BatPad       = 3,   // BAT_PAD      ("PAD 85%" / "PAD --%")
    BatLite      = 4,   // BAT_LITE     ("LITE 3.95V" / "LITE USB")
    RxVin        = 5,   // RX_VIN       ("VIN 24.8V" / "VIN USB")
    RxBuses      = 6,   // RX_BUSES     ("CAN 125k" / "CAN 500k" / "CAN 1M")
    BatDroidL    = 7,   // BAT_DROID_L  ("L:HI" / "L:85%" / "L:25.1V" / "L:--")
    BatDroidR    = 8,   // BAT_DROID_R  ("R:HI" / "R:84%" / "R:25.0V" / "R:--")
    BatDroidDome = 9,   // BAT_DROID_D  ("D:HI" / "D:--")
    CanBoards    = 10,  // CAN_BOARDS   ("K F D M R" / "KFDMR")
    ActiveFx     = 11,  // ACTIVE_FX    ("FX #8" / "FX IDLE")
    ActiveSound  = 12,  // ACTIVE_SOUND ("SND B2 #42" / "SND --")
};

enum class OsdPowerState : uint8_t {
    Active   = 0,  // 100% configured brightness (cfg.disp_bright)
    Dimmed   = 1,  // 15% dim level after disp_sleep_s / 2 without activity
    Sleeping = 2,  // Hardware sleep (OLED 0xAE / TFT backlight 0%) after disp_sleep_s
};

struct DisplayGeometry {
    DisplayType type = DisplayType::None;
    uint16_t phys_width = 0;
    uint16_t phys_height = 0;
    uint16_t logical_width = 0;
    uint16_t logical_height = 0;
    uint8_t rotation = 0;  // 0..3 (0, 90, 180, 270 deg CW)
    bool is_oled = false;
    bool is_color_tft = false;
};

// Returns physical & rotated logical dimensions for disp_type (0..4) and disp_rot (0..3).
DisplayGeometry getDisplayGeometry(DisplayType type, uint8_t rotation);

// Maps logical (lx, ly) in [0..logical_w) x [0..logical_h) -> physical panel (px, py).
bool mapLogicalToPhysicalPixel(const DisplayGeometry& geom,
                               int16_t lx,
                               int16_t ly,
                               uint16_t* out_px,
                               uint16_t* out_py);

// Big-endian / native RGB565 color helpers
namespace OsdColor {
constexpr uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
    return static_cast<uint16_t>(
        ((static_cast<uint16_t>(r & 0xF8u)) << 8) |
        ((static_cast<uint16_t>(g & 0xFCu)) << 3) |
        ((static_cast<uint16_t>(b) >> 3)));
}

constexpr uint16_t toBigEndian16(uint16_t v) {
    return static_cast<uint16_t>((v >> 8) | (v << 8));
}

constexpr uint16_t kBlack      = rgb565(0, 0, 0);
constexpr uint16_t kWhite      = rgb565(255, 255, 255);
constexpr uint16_t kLightGray  = rgb565(190, 200, 210);
constexpr uint16_t kDarkSlate  = rgb565(24, 36, 52);
constexpr uint16_t kDivider    = rgb565(56, 76, 104);
constexpr uint16_t kCyan       = rgb565(0, 210, 255);
constexpr uint16_t kGreen      = rgb565(32, 230, 96);
constexpr uint16_t kAmber      = rgb565(255, 185, 0);
constexpr uint16_t kRed        = rgb565(255, 52, 52);
}  // namespace OsdColor

// Unified live snapshot fed to both the OSD renderer and the burn-in sleep/wake controller
struct OsdRenderInput {
    SystemHealthState health{};
    uint16_t can_kbps = 125;
    bool rx_anti_lurch_hold = false;
    bool rx_ever_linked = false;
};

// Formats a single ADR 0005 widget string into out_buf (always NUL-terminated).
void formatOsdWidget(OsdWidgetId widget,
                     const OsdRenderInput& in,
                     char* out_buf,
                     size_t out_cap,
                     bool compact = false);

// Returns 5-column (bits 0..6 = top..bottom row) bitmap for printable ASCII 0x20..0x7E.
const uint8_t* getFont5x7Glyph(char c);

// Compact stack-allocated display list (zero heap) shared between 1bpp OLED and RGB565 TFT bands
struct OsdDrawCmd {
    enum class Kind : uint8_t {
        FillRect = 0,
        Text     = 1,
    };

    Kind kind = Kind::FillRect;
    int16_t x = 0;
    int16_t y = 0;
    uint16_t w = 0;
    uint16_t h = 0;
    uint8_t scale = 1;
    uint16_t fg_rgb565 = OsdColor::kWhite;
    uint16_t bg_rgb565 = OsdColor::kBlack;
    bool mono_invert = false;  // When true on 1bpp OLED: clears rect/draws dark-on-lit text
    bool mono_fill = true;     // For FillRect on 1bpp OLED: true = lit pixels, false = cleared
    char text[28] = {};
};

struct OsdScene {
    static constexpr size_t kMaxCmds = 28u;

    DisplayGeometry geom{};
    OsdDrawCmd cmds[kMaxCmds] = {};
    size_t count = 0;

    void addRect(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t rgb565, bool mono_on = true);
    void addText(int16_t x,
                 int16_t y,
                 uint8_t scale,
                 uint16_t fg_rgb565,
                 uint16_t bg_rgb565,
                 bool mono_invert,
                 const char* str);
};

// Builds the Tier 1 diagnostic OSD scene for any configured display geometry & rotation.
void buildDiagnosticOsdScene(const DisplayGeometry& geom,
                             const OsdRenderInput& in,
                             OsdScene* out_scene);

// Rasterizes an OsdScene into a monochrome SSD1306/SH1106 vertical-byte page buffer
// (phys_width * (phys_height / 8) bytes: 512 B for 128x32, 1,024 B for 128x64).
size_t rasterizeSceneToOledPageBuffer(const OsdScene& scene,
                                      uint8_t* out_pages,
                                      size_t out_cap);

// Reads back a single physical pixel from a rasterized SSD1306/SH1106 page buffer.
bool readOledPagePixel(const DisplayGeometry& geom,
                       const uint8_t* pages,
                       uint16_t px,
                       uint16_t py);

// Rasterizes an OsdScene into a horizontal physical band [py_start, py_start + band_h)
// of big-endian (or native-endian when big_endian == false) RGB565 pixels (phys_width * band_h).
void rasterizeSceneToRgb565Band(const OsdScene& scene,
                                uint16_t py_start,
                                uint16_t band_h,
                                uint16_t* out_pixels,
                                bool big_endian = true);

// ---------------------------------------------------------------------------
// Burn-In Dim / Sleep / Wake Power State Machine (cfg.disp_sleep_s, default 120 s)
// ---------------------------------------------------------------------------
//   - Active (0 .. disp_sleep_s/2): 100% of cfg.disp_bright
//   - Dimmed (disp_sleep_s/2 .. disp_sleep_s): 15% contrast / PWM backlight
//   - Sleeping (>= disp_sleep_s): 0% / OLED hardware sleep 0xAE
//   - Wakes immediately on physical/gamepad button press, link/arm/failsafe/pairing/mode
//     transition, droid battery/CAN alarm increase, or fx_seq/sound_seq/rumble_seq increment!
class OsdBurnInController {
public:
    static constexpr uint8_t kDimmedScalePct = 15u;

    void reset(uint32_t now_ms);

    // Evaluates wake triggers and elapsed idle timeout; returns current power state.
    OsdPowerState update(uint32_t now_ms,
                         const R2MoteConfig& cfg,
                         const OsdRenderInput& input,
                         bool* out_woke_up = nullptr);

    void forceWake(uint32_t now_ms);

    OsdPowerState powerState() const { return state_; }
    uint8_t effectiveBrightness(const R2MoteConfig& cfg) const;
    uint8_t effectiveScalePct() const;
    uint32_t lastActivityMs() const { return last_activity_ms_; }

private:
    static uint8_t computeAlarmMask(const OsdRenderInput& in);

    bool synced_ = false;
    uint32_t last_activity_ms_ = 0;
    OsdPowerState state_ = OsdPowerState::Active;

    // Latched state for edge detection
    OperatingMode prev_mode_ = OperatingMode::Normal;
    bool prev_rf_linked_ = false;
    bool prev_armed_ = false;
    bool prev_failsafe_ = true;
    bool prev_pairing_ = false;
    bool prev_btn_bind_ = false;
    bool prev_btn_pair_ = false;
    uint16_t prev_pad_buttons_ = 0;
    uint8_t prev_alarm_mask_ = 0;
    uint16_t prev_boards_mask_ = 0;
    uint8_t prev_fx_seq_ = 0;
    uint8_t prev_sound_seq_ = 0;
    uint8_t prev_rumble_seq_ = 0;
};

}  // namespace r2mote
