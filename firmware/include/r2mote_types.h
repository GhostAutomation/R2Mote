#pragma once

#include <cstdint>
#include <cstring>

// Shared Domain Types & Wire Constants across R2Mote Firmware (#13, #14, #15, #16)
// Authoritative References: ADRs 0001, 0002, 0003, 0004, 0005, 0006

namespace r2mote {

enum class BoardRole : uint8_t {
    Lite = 1,
    Rx   = 2,
};

constexpr BoardRole activeCompiledRole() {
#if defined(R2MOTE_ROLE_RX)
    return BoardRole::Rx;
#else
    return BoardRole::Lite;
#endif
}

constexpr const char* roleSentinelName(BoardRole role) {
    return (role == BoardRole::Rx) ? "R2MOTE_RX" : "R2MOTE_LITE";
}

constexpr const char* roleMdnsHostname(BoardRole role) {
    return (role == BoardRole::Rx) ? "r2mote-rx" : "r2mote-lite";
}

constexpr const char* roleSoftApPrefix(BoardRole role) {
    return (role == BoardRole::Rx) ? "R2Mote-RX" : "R2Mote-Lite";
}

enum class OperatingMode : uint8_t {
    Normal          = 0,
    Maintenance     = 1,
    ElrsPassthrough = 2,
};

enum class DisplayType : uint8_t {
    None          = 0,
    I2cOled128x32 = 1,
    I2cOled128x64 = 2,
    SpiTft160x80  = 3,
    SpiTft240x240 = 4,
};

enum class RxSerialMode : uint8_t {
    Disabled         = 0,
    R2MoteFramedUart = 1,
    Sbus             = 2,
    Ibus             = 3,
    CrsfPassthrough  = 4,
};

enum class WifiMaintenanceMode : uint8_t {
    SoftAp      = 0,
    StaFallback = 1,
};

enum class GamepadTransport : uint8_t {
    None             = 0,
    BluetoothBle     = 1,
    BluetoothClassic = 2,
    UsbHost          = 3,
};

// Unified 16-button digital bitmask + digitized LT/RT bits (ADR 0006)
namespace R2Btn {
constexpr uint32_t A          = (1u << 0);
constexpr uint32_t Cross      = A;
constexpr uint32_t B          = (1u << 1);
constexpr uint32_t Circle     = B;
constexpr uint32_t X          = (1u << 2);
constexpr uint32_t Square     = X;
constexpr uint32_t Y          = (1u << 3);
constexpr uint32_t Triangle   = Y;
constexpr uint32_t LB         = (1u << 4);
constexpr uint32_t L1         = LB;
constexpr uint32_t RB         = (1u << 5);
constexpr uint32_t R1         = RB;
constexpr uint32_t L3         = (1u << 6);
constexpr uint32_t LeftStick  = L3;
constexpr uint32_t R3         = (1u << 7);
constexpr uint32_t RightStick = R3;
constexpr uint32_t DpadUp     = (1u << 8);
constexpr uint32_t DpadDown   = (1u << 9);
constexpr uint32_t DpadLeft   = (1u << 10);
constexpr uint32_t DpadRight  = (1u << 11);
constexpr uint32_t View       = (1u << 12);
constexpr uint32_t Select     = View;
constexpr uint32_t Share      = View;
constexpr uint32_t Create     = View;
constexpr uint32_t Menu       = (1u << 13);
constexpr uint32_t Start      = Menu;
constexpr uint32_t Options    = Menu;
constexpr uint32_t Guide       = (1u << 14);
constexpr uint32_t Xbox        = Guide;
constexpr uint32_t PlayStation = Guide;
#ifndef PS
constexpr uint32_t PS          = Guide;
#endif
constexpr uint32_t AuxShare    = (1u << 15);
// Bits 16..17 used by R2MoteDroid Schmitt-digitized triggers (ADR 0006)
constexpr uint32_t LT         = (1u << 16);
constexpr uint32_t L2         = LT;
constexpr uint32_t RT         = (1u << 17);
constexpr uint32_t R2         = RT;
}  // namespace R2Btn

// Gamepad state produced by #14 (Bluepad32 / MAX3421E) and consumed by #15/#16
struct GamepadState {
    int16_t lx = 0;                 // -32767..+32767 (0 = neutral)
    int16_t ly = 0;                 // -32767..+32767 (0 = neutral)
    int16_t rx = 0;                 // -32767..+32767 (0 = neutral)
    int16_t ry = 0;                 // -32767..+32767 (0 = neutral)
    uint16_t lt = 0;                // 0..1023 (10-bit proportional trigger for CRSF CH5)
    uint16_t rt = 0;                // 0..1023 (10-bit proportional trigger for CRSF CH6)
    uint16_t buttons = 0;           // 16-bit digital button mask (CH7 = lo<<1, CH8 = hi<<1)
    uint16_t clicked_buttons = 0;   // Rising-edge click latch for CAN 0x100
    uint8_t battery_pct = 255;      // 0..100% (255 = unknown)
    GamepadTransport transport = GamepadTransport::None;
    bool connected = false;
    bool armed = false;
    uint32_t last_packet_ms = 0;    // Fresh incoming HID report timestamp for <250ms Hop-1 watchdog

    void resetToNeutralDisarmed() {
        lx = 0;
        ly = 0;
        rx = 0;
        ry = 0;
        lt = 0;
        rt = 0;
        buttons = 0;
        clicked_buttons = 0;
        armed = false;
    }

    constexpr uint8_t buttonsLo() const { return static_cast<uint8_t>(buttons & 0xFFu); }
    constexpr uint8_t buttonsHi() const { return static_cast<uint8_t>((buttons >> 8) & 0xFFu); }
    constexpr uint8_t ltU8() const { return static_cast<uint8_t>((lt * 255u) / 1023u); }
    constexpr uint8_t rtU8() const { return static_cast<uint8_t>((rt * 255u) / 1023u); }
};

// Per-category NVS-toggleable Controller Rumble categories (ADR 0002 & ADR 0006, Issue #15)
enum class RumbleCategory : uint8_t {
    LinkReady          = 0,  // rmb_ready:     1 x 150 ms Weak
    RfFailsafe         = 1,  // rmb_failsafe:  3 x 120 ms Weak (repeats every 5s)
    DroidAlarm         = 2,  // rmb_droid_alm: 2 x 400 ms Strong (3 x 400 ms critical)
    OperatorLowBattery = 3,  // rmb_op_bat:    Strong 200 ms -> Weak 200 ms sweep (<25% / <20%)
    DroidNotify        = 4,  // rmb_notify:    explicit rx.notify() via rumbleCmd / rumbleSeq
};

// Explicit droid-initiated haptic notification patterns in CRSF 0x5205 / CAN 0x310
enum class RumbleNotifyPattern : uint8_t {
    None      = 0,
    ShortTick = 1,  // 1 x 50 ms Weak
    DoubleTap = 2,  // 2 x 80 ms Weak
    Warning   = 3,  // 1 x 300 ms Strong
    Critical  = 4,  // 3 x 400 ms Strong
};

// CRSF 0x80 (0xF2) R2Mote Droid Telemetry appid namespace (ADR 0005)
namespace TelemetryAppId {
constexpr uint16_t kSystemAndCanHealth = 0x5200;
constexpr uint16_t kBatteryLevelsFlags = 0x5201;
constexpr uint16_t kBatteryVoltagesLR  = 0x5202;
constexpr uint16_t kBatteryVoltDomeRx  = 0x5203;
constexpr uint16_t kActiveSound        = 0x5204;
constexpr uint16_t kActiveFxAndNotify  = 0x5205;
constexpr uint16_t kCustom0            = 0x520E;
constexpr uint16_t kCustom1            = 0x520F;
}  // namespace TelemetryAppId

// C2B5 CAN 2.0A Frame IDs & Board ID (ADR 0006, Issue #16)
namespace C2B5Can {
constexpr uint8_t kBoardIdR2MoteRx      = 4;
constexpr uint16_t kCanIdBoardAnnounce  = 0x010;
constexpr uint16_t kCanIdBoardCheck     = 0x011;
constexpr uint16_t kCanIdControllerState  = 0x100;
constexpr uint16_t kCanIdControllerAnalog = 0x101;
constexpr uint16_t kCanIdBatteryState     = 0x300;
constexpr uint16_t kCanIdDroidTelemetry   = 0x310;
constexpr uint16_t kCanIdSoundTelemetry   = 0x311;
}  // namespace C2B5Can

struct BatteryPackTelemetry {
    bool present = false;
    uint8_t level = 3;         // 0=Low, 1=Med, 2=High, 3=Unknown
    uint8_t pct = 127;         // 0..100%, 127 = unknown (ADR 0005)
    uint16_t millivolts = 0;   // 0 = unmeasured

    constexpr uint16_t pack10Bit() const {
        const uint16_t p = present ? 1u : 0u;
        const uint16_t l = static_cast<uint16_t>(level & 0x03u);
        const uint16_t c = static_cast<uint16_t>(pct & 0x7Fu);
        return static_cast<uint16_t>((p << 9) | (l << 7) | c);
    }

    static constexpr BatteryPackTelemetry unpack10Bit(uint16_t raw10, uint16_t mv = 0) {
        BatteryPackTelemetry out{};
        out.present = ((raw10 >> 9) & 0x01u) != 0;
        out.level = static_cast<uint8_t>((raw10 >> 7) & 0x03u);
        out.pct = static_cast<uint8_t>(raw10 & 0x7Fu);
        out.millivolts = mv;
        return out;
    }
};

// Canonical Droid Telemetry state shared between #15 (CRSF 0x80) and #16 (CAN + OSD)
struct DroidTelemetryState {
    uint16_t online_boards_mask = 0;  // 0x5200 [15:0]
    uint8_t status_flags = 0;         // 0x5200 [23:16] (bit0=armed, bit1=failsafe, bit2=charging, bits[4:3]=alarm)
    uint8_t proto_ver = 1;            // 0x5200 [27:24]
    uint8_t frame_seq = 0;            // 0x5200 [31:28]

    BatteryPackTelemetry battery_left{};
    BatteryPackTelemetry battery_right{};
    BatteryPackTelemetry battery_dome{};
    uint16_t rx_vin_mv = 0;           // 0x5203 [31:16] from RX GPIO34 ADC_PWR (11:1)

    bool sound_playing = false;       // 0x5204 [0] (visual OSD only; never auto-rumbles)
    uint8_t sound_seq = 0;            // 0x5204 [7:1] 7-bit monotonic counter
    uint8_t sound_bank = 0;           // 0x5204 [15:8]
    uint16_t sound_track = 0;         // 0x5204 [31:16]

    uint8_t active_effect_id = 0;     // 0x5205 [7:0] (visual OSD only; never auto-rumbles)
    uint8_t fx_seq = 0;               // 0x5205 [15:8]
    RumbleNotifyPattern rumble_cmd = RumbleNotifyPattern::None;  // 0x5205 [23:16]
    uint8_t rumble_seq = 0;           // 0x5205 [31:24]

    uint32_t custom_0 = 0;            // 0x520E
    uint32_t custom_1 = 0;            // 0x520F
    char flight_mode_label[17] = {};  // CRSF 0x21 <= 16 ASCII chars + NUL
    uint32_t last_update_ms = 0;
};

// Runtime System Health & Live Diagnostic Snapshot (#13, #15, #16, #17)
struct SystemHealthState {
    BoardRole role = activeCompiledRole();
    OperatingMode mode = OperatingMode::Normal;
    bool self_test_passed = false;
    bool nvs_ready = false;
    bool littlefs_ready = false;
    bool adc_ready = false;
    bool ota_pending_verify = false;
    bool ota_marked_valid = false;
    bool failsafe_active = true;
    bool armed = false;
    bool pairing_active = false;
    bool rf_linked = false;
    uint8_t rf_lq_pct = 0;
    int8_t rf_rssi_dbm = -120;
    uint16_t power_rail_mv = 0;      // vbat_mV on Lite (2:1), rxVin_mV on RX (11:1)
    uint8_t lite_battery_pct = 0;    // 0..100% on Lite, 0 on RX
    bool btn_bind_wifi_pressed = false;
    bool btn_pair_pressed = false;
    uint32_t free_heap_bytes = 0;
    uint32_t min_free_heap_bytes = 0;
    uint32_t littlefs_total_bytes = 0;
    uint32_t littlefs_used_bytes = 0;
    uint32_t maintenance_idle_remaining_ms = 0;
    uint32_t uptime_ms = 0;
    GamepadState gamepad{};
    DroidTelemetryState telemetry{};
};

struct FirmwareInfoSnapshot {
    BoardRole role = activeCompiledRole();
    uint8_t flash_mb = 4;
    char fw_version[16] = "0.1.0";
    char running_partition[17] = "app0";
    uint32_t running_partition_addr = 0x10000;
    uint32_t running_partition_size = 0x1E0000;
    char next_ota_partition[17] = "app1";
    uint8_t mac[6] = {0, 0, 0, 0, 0, 0};
    uint32_t sentinel_magic = 0;
    OperatingMode mode = OperatingMode::Normal;
    uint32_t reset_reason_code = 0;
    uint32_t uptime_ms = 0;
};

}  // namespace r2mote
