#pragma once

#include <cstdint>

#include "r2mote_button.h"
#include "r2mote_nvs.h"
#include "r2mote_types.h"

// Portable, 100% Unit-Testable Wireless Gamepad Core Engine (Issue #14 & ADR 0002)
// Decouples deterministic normalization, smooth rescaled deadzone, 16-button rising-edge
// latching, native uni_bt_allowlist Convention Lock FSM, 3s PAIR -> 30s exclusive window,
// 200ms neutral anti-lurch guard, and <250ms (240ms) Hop-1 packet-freshness watchdog
// from the ESP32 CPU0 Bluepad32/BTstack HAL.

namespace r2mote {

constexpr int32_t kBluepadAxisMin              = -512;
constexpr int32_t kBluepadAxisMax              = 511;
constexpr int32_t kBluepadTriggerMax           = 1023;
constexpr uint8_t kMaxStickDeadzonePct         = 30u;

constexpr uint32_t kHop1FreshnessTimeoutMs     = 240u;   // < 250 ms Hop-1 failsafe SLA
constexpr uint32_t kAntiLurchNeutralHoldMs     = 200u;   // 200 ms neutral-stick check on connect
constexpr uint32_t kPairingWindowDurationMs    = 30000u; // 30 s exclusive pairing window
constexpr uint32_t kPairButtonShortPressMaxMs  = 500u;   // < 500 ms reserved for Tier 2 OSD page cycle

// Canonical Bluepad32 uni_gamepad_t bit positions (verified via static_assert in hal_gamepad_lite.cpp)
namespace BluepadBits {
constexpr uint16_t kButtonA         = (1u << 0);
constexpr uint16_t kButtonB         = (1u << 1);
constexpr uint16_t kButtonX         = (1u << 2);
constexpr uint16_t kButtonY         = (1u << 3);
constexpr uint16_t kButtonShoulderL = (1u << 4);
constexpr uint16_t kButtonShoulderR = (1u << 5);
constexpr uint16_t kButtonTriggerL  = (1u << 6);
constexpr uint16_t kButtonTriggerR  = (1u << 7);
constexpr uint16_t kButtonThumbL    = (1u << 8);
constexpr uint16_t kButtonThumbR    = (1u << 9);

constexpr uint8_t kDpadUp           = (1u << 0);
constexpr uint8_t kDpadDown         = (1u << 1);
constexpr uint8_t kDpadRight        = (1u << 2);
constexpr uint8_t kDpadLeft         = (1u << 3);

constexpr uint8_t kMiscSystem       = (1u << 0);  // Xbox / PS / Guide
constexpr uint8_t kMiscSelect       = (1u << 1);  // View / Share / Create
constexpr uint8_t kMiscStart        = (1u << 2);  // Menu / Options
constexpr uint8_t kMiscCapture      = (1u << 3);  // Series Share / Mute / AuxShare
}  // namespace BluepadBits

// Raw sample extracted from Bluepad32 uni_controller_t inside CPU0 on_controller_data
struct RawBluepadControllerSample {
    int32_t axis_x = 0;       // -512..+511
    int32_t axis_y = 0;       // -512..+511
    int32_t axis_rx = 0;      // -512..+511
    int32_t axis_ry = 0;      // -512..+511
    int32_t brake = 0;        // 0..1023 (LT / L2)
    int32_t throttle = 0;     // 0..1023 (RT / R2)
    uint16_t buttons = 0;     // BluepadBits::kButton*
    uint8_t dpad = 0;         // BluepadBits::kDpad*
    uint8_t misc_buttons = 0; // BluepadBits::kMisc*
    uint8_t battery = 255;    // 0..254 Bluepad32 scale (or 0..100 when direct_pct_mode), 255 = unknown
    bool direct_pct_mode = false;
    bool sony_ds_scale = false;  // True for DualShock 4 / DualSense (1..251 -> 0..100%)
    GamepadTransport transport = GamepadTransport::BluetoothBle;
};

// Pure normalization helpers
int16_t normalizeBluepadAxis(int32_t raw_axis, uint8_t deadzone_pct, bool invert);
uint16_t normalizeBluepadTrigger(int32_t raw_trigger);
uint16_t mapBluepadButtonsToR2Mask(uint16_t bp_buttons, uint8_t bp_dpad, uint8_t bp_misc);
uint8_t encodeBlePctToBluepadBattery(uint8_t pct);
uint8_t normalizeBluepadBattery(uint8_t raw_battery,
                                bool direct_pct_mode = false,
                                bool sony_ds_scale = false);
bool isGamepadInputNeutral(const GamepadState& state);
const char* gamepadTransportString(GamepadTransport transport);

// Abstract radio/NVS operations bound to native uni_bt_allowlist & uni_bt_*_safe on CPU0
// (NEVER uses deprecated uni_bt_enable_new_connections_safe!)
class BluepadRadioOps {
public:
    virtual ~BluepadRadioOps() = default;

    virtual void allowlistRemoveAll() = 0;
    virtual void allowlistAddAddr(const uint8_t mac[kPairedMacLen]) = 0;
    virtual void allowlistSetEnabled(bool enabled) = 0;

    virtual void startScanningAndAutoconnect() = 0;
    virtual void stopScanning() = 0;
    virtual void disconnectDevice(int device_idx) = 0;

    virtual bool persistPairedConfig(const R2MoteConfig& updated_cfg) = 0;
};

class LiteGamepadEngine {
public:
    LiteGamepadEngine();

    void init(const R2MoteConfig& initial_cfg,
              BluepadRadioOps* ops,
              uint32_t now_ms,
              bool raw_pair_pressed_at_boot = false);

    // Live NVS config update (e.g. WebSerial SET_CONFIG changing deadzone, inversion, or lock)
    void applyConfig(const R2MoteConfig& updated_cfg, uint32_t now_ms);

    const R2MoteConfig& activeConfig() const { return cfg_; }
    bool isPairingActive() const { return pairing_active_; }
    uint32_t pairingRemainingMs(uint32_t now_ms) const;

    // Bluepad32 lifecycle callbacks (invoked from CPU0 BTstack thread)
    bool onDeviceDiscovered(const uint8_t mac[kPairedMacLen]) const;
    bool onDeviceConnected(int device_idx,
                           const uint8_t mac[kPairedMacLen],
                           GamepadTransport transport,
                           uint32_t now_ms);
    bool onDeviceReady(int device_idx,
                       const uint8_t mac[kPairedMacLen],
                       GamepadTransport transport,
                       uint32_t now_ms);
    void onDeviceDisconnected(int device_idx, uint32_t now_ms);

    // Actual incoming HID report callback (ONLY place that updates last_packet_ms!)
    void onControllerData(const RawBluepadControllerSample& sample, uint32_t now_ms);

    // Periodic supervisor tick (PAIR GPIO36 3s hold + 30s timeout + Hop-1 watchdog)
    // Completely ignores PAIR button holds/presses whenever is_armed == true!
    void tick(uint32_t now_ms, bool raw_pair_pressed, bool is_armed);

    //Evaluates Hop-1 <250ms (240ms) watchdog & 200ms anti-lurch and returns latest state.
    // When consume_clicks == true (default for #15 CPU1 CRSF/CAN loop), atomically clears
    // latched rising-edge clicked_buttons; pass false for non-consuming status reads.
    GamepadState getLatestState(uint32_t now_ms, bool consume_clicks = true);

    // Tier 2 (#18 MAX3421E) wired / Xbox 360 dongle override hook
    void setUsbGamepadOverride(bool active, const GamepadState* usb_state, uint32_t now_ms);
    bool isUsbOverrideActive() const { return usb_override_active_; }

    // Short press (<500ms) counter reserved for Tier 2 (#19) OSD page cycling
    bool consumePairShortPress();

    int activeDeviceIdx() const { return active_dev_idx_; }
    bool isBluetoothConnected() const { return bt_connected_ && bt_ready_; }

private:
    void syncAllowlistAndScanning();
    void enterExclusivePairingWindow(uint32_t now_ms);
    void cancelPairingWindowAndRestore();
    void evaluateHop1WatchdogAndArming(uint32_t now_ms);
    static bool isZeroMac(const uint8_t mac[kPairedMacLen]);

    R2MoteConfig cfg_{};
    BluepadRadioOps* ops_ = nullptr;
    ButtonHoldFsm pair_btn_;

    // Pairing window state
    bool pairing_active_ = false;
    uint32_t pairing_start_ms_ = 0;
    uint8_t prev_lock_enabled_ = 1;
    uint8_t prev_paired_mac_[kPairedMacLen] = {};
    bool pair_short_press_latched_ = false;

    // Active Bluetooth controller slot
    bool bt_connected_ = false;
    bool bt_ready_ = false;
    int active_dev_idx_ = -1;
    uint8_t active_mac_[kPairedMacLen] = {};
    bool has_first_report_ = false;
    bool neutral_verified_ = false;
    bool has_neutral_anchor_ = false;
    bool last_raw_neutral_ = false;
    uint32_t neutral_since_ms_ = 0;
    uint16_t prev_buttons_ = 0;
    uint16_t latched_clicks_ = 0;
    GamepadState bt_state_{};

    // Tier 2 MAX3421E USB Host override state
    bool usb_override_active_ = false;
    uint16_t usb_prev_buttons_ = 0;
    uint16_t usb_latched_clicks_ = 0;
    GamepadState usb_state_{};
};

}  // namespace r2mote
