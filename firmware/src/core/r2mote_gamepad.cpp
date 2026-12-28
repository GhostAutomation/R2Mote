#include "r2mote_gamepad.h"

#include <algorithm>
#include <cstring>

namespace r2mote {

int16_t normalizeBluepadAxis(int32_t raw_axis, uint8_t deadzone_pct, bool invert) {
    const int32_t clamped = std::max(kBluepadAxisMin, std::min(kBluepadAxisMax, raw_axis));
    const uint8_t dz_pct = std::min(deadzone_pct, kMaxStickDeadzonePct);

    int32_t out = 0;
    if (clamped != 0) {
        const bool neg = (clamped < 0);
        const int32_t abs_raw = neg ? -clamped : clamped;
        const int32_t max_raw = neg ? -kBluepadAxisMin : kBluepadAxisMax;  // 512 negative, 511 positive

        // Scale raw magnitude linearly into 0..32767
        const int32_t mag_32k = (abs_raw * 32767 + (max_raw / 2)) / max_raw;
        const int32_t dz_thresh = (static_cast<int32_t>(dz_pct) * 32767 + 50) / 100;

        if (mag_32k <= dz_thresh) {
            out = 0;
        } else {
            const int32_t span = 32767 - dz_thresh;
            const int32_t rescaled = ((mag_32k - dz_thresh) * 32767 + (span / 2)) / span;
            const int32_t bounded = std::min<int32_t>(32767, std::max<int32_t>(0, rescaled));
            out = neg ? -bounded : bounded;
        }
    }

    if (invert) {
        out = -out;  // Safe: out is strictly in [-32767, +32767], never -32768
    }
    return static_cast<int16_t>(out);
}

uint16_t normalizeBluepadTrigger(int32_t raw_trigger) {
    const int32_t clamped = std::max<int32_t>(0, std::min(kBluepadTriggerMax, raw_trigger));
    return static_cast<uint16_t>(clamped);
}

uint16_t mapBluepadButtonsToR2Mask(uint16_t bp_buttons, uint8_t bp_dpad, uint8_t bp_misc) {
    uint16_t out = 0;

    if ((bp_buttons & BluepadBits::kButtonA) != 0)         out |= static_cast<uint16_t>(R2Btn::A);
    if ((bp_buttons & BluepadBits::kButtonB) != 0)         out |= static_cast<uint16_t>(R2Btn::B);
    if ((bp_buttons & BluepadBits::kButtonX) != 0)         out |= static_cast<uint16_t>(R2Btn::X);
    if ((bp_buttons & BluepadBits::kButtonY) != 0)         out |= static_cast<uint16_t>(R2Btn::Y);
    if ((bp_buttons & BluepadBits::kButtonShoulderL) != 0) out |= static_cast<uint16_t>(R2Btn::LB);
    if ((bp_buttons & BluepadBits::kButtonShoulderR) != 0) out |= static_cast<uint16_t>(R2Btn::RB);
    if ((bp_buttons & BluepadBits::kButtonThumbL) != 0)    out |= static_cast<uint16_t>(R2Btn::L3);
    if ((bp_buttons & BluepadBits::kButtonThumbR) != 0)    out |= static_cast<uint16_t>(R2Btn::R3);

    if ((bp_dpad & BluepadBits::kDpadUp) != 0)             out |= static_cast<uint16_t>(R2Btn::DpadUp);
    if ((bp_dpad & BluepadBits::kDpadDown) != 0)           out |= static_cast<uint16_t>(R2Btn::DpadDown);
    if ((bp_dpad & BluepadBits::kDpadLeft) != 0)           out |= static_cast<uint16_t>(R2Btn::DpadLeft);
    if ((bp_dpad & BluepadBits::kDpadRight) != 0)          out |= static_cast<uint16_t>(R2Btn::DpadRight);

    if ((bp_misc & BluepadBits::kMiscSelect) != 0)         out |= static_cast<uint16_t>(R2Btn::View);
    if ((bp_misc & BluepadBits::kMiscStart) != 0)          out |= static_cast<uint16_t>(R2Btn::Menu);
    if ((bp_misc & BluepadBits::kMiscSystem) != 0)         out |= static_cast<uint16_t>(R2Btn::Guide);
    if ((bp_misc & BluepadBits::kMiscCapture) != 0)        out |= static_cast<uint16_t>(R2Btn::AuxShare);

    return out;
}

uint8_t encodeBlePctToBluepadBattery(uint8_t pct) {
    if (pct > 100u) {
        pct = 100u;
    }
    return static_cast<uint8_t>((static_cast<uint32_t>(pct) * 254u + 50u) / 100u);
}

uint8_t normalizeBluepadBattery(uint8_t raw_battery,
                                bool direct_pct_mode,
                                bool sony_ds_scale) {
    if (raw_battery == 255u) {
        return 255u;
    }
    if (direct_pct_mode) {
        return (raw_battery <= 100u) ? raw_battery : 255u;
    }
    if (sony_ds_scale) {
        // DualShock 4 / DualSense parsers encode (0..10)*25 + 1 -> 1..251 (0 = unavailable)
        if (raw_battery == 0u) {
            return 255u;
        }
        if (raw_battery >= 251u) {
            return 100u;
        }
        return static_cast<uint8_t>(
            (static_cast<uint32_t>(raw_battery - 1u) * 100u + 125u) / 250u);
    }
    // Standard 0..254 Bluepad32 scale -> 0..100%
    return static_cast<uint8_t>((static_cast<uint32_t>(raw_battery) * 100u + 127u) / 254u);
}

bool isGamepadInputNeutral(const GamepadState& state) {
    return (state.lx == 0) && (state.ly == 0) &&
           (state.rx == 0) && (state.ry == 0) &&
           (state.lt == 0) && (state.rt == 0) &&
           (state.buttons == 0);
}

const char* gamepadTransportString(GamepadTransport transport) {
    switch (transport) {
        case GamepadTransport::None:
            return "none";
        case GamepadTransport::BluetoothBle:
            return "ble";
        case GamepadTransport::BluetoothClassic:
            return "bt_classic";
        case GamepadTransport::UsbHost:
            return "usb";
    }
    return "none";
}

LiteGamepadEngine::LiteGamepadEngine()
    : pair_btn_(ButtonHoldFsm::kPairHoldMs, kPairButtonShortPressMaxMs) {}

bool LiteGamepadEngine::isZeroMac(const uint8_t mac[kPairedMacLen]) {
    if (mac == nullptr) {
        return true;
    }
    for (size_t i = 0; i < kPairedMacLen; ++i) {
        if (mac[i] != 0u) {
            return false;
        }
    }
    return true;
}

void LiteGamepadEngine::init(const R2MoteConfig& initial_cfg,
                             BluepadRadioOps* ops,
                             uint32_t now_ms,
                             bool raw_pair_pressed_at_boot) {
    cfg_ = initial_cfg;
    ops_ = ops;
    pair_btn_.reset(now_ms, raw_pair_pressed_at_boot);

    pairing_active_ = false;
    pairing_start_ms_ = 0;
    pair_short_press_latched_ = false;

    bt_connected_ = false;
    bt_ready_ = false;
    active_dev_idx_ = -1;
    std::memset(active_mac_, 0, sizeof(active_mac_));
    has_first_report_ = false;
    neutral_verified_ = false;
    has_neutral_anchor_ = false;
    last_raw_neutral_ = false;
    neutral_since_ms_ = 0;
    prev_buttons_ = 0;
    latched_clicks_ = 0;

    bt_state_ = GamepadState{};
    bt_state_.resetToNeutralDisarmed();

    usb_override_active_ = false;
    usb_prev_buttons_ = 0;
    usb_latched_clicks_ = 0;
    usb_state_ = GamepadState{};

    syncAllowlistAndScanning();
}

void LiteGamepadEngine::syncAllowlistAndScanning() {
    if (ops_ == nullptr) {
        return;
    }

    if (cfg_.lock_enabled != 0u) {
        ops_->allowlistRemoveAll();
        if (cfg_.hasPairedMac()) {
            ops_->allowlistAddAddr(cfg_.paired_mac);
        }
        ops_->allowlistSetEnabled(true);
    } else {
        ops_->allowlistSetEnabled(false);
    }

    if (bt_connected_ && bt_ready_) {
        ops_->stopScanning();
    } else {
        ops_->startScanningAndAutoconnect();
    }
}

void LiteGamepadEngine::applyConfig(const R2MoteConfig& updated_cfg, uint32_t now_ms) {
    (void)now_ms;
    cfg_ = updated_cfg;

    if (pairing_active_) {
        // Update rollback snapshot if WebSerial edited config mid-pairing, keep window open
        prev_lock_enabled_ = cfg_.lock_enabled;
        std::memcpy(prev_paired_mac_, cfg_.paired_mac, kPairedMacLen);
        return;
    }

    // If Convention Lock is enabled and currently connected pad does not match paired_mac, disconnect it
    if (bt_connected_ && cfg_.lock_enabled != 0u) {
        if (!cfg_.hasPairedMac() || std::memcmp(active_mac_, cfg_.paired_mac, kPairedMacLen) != 0) {
            const int old_idx = active_dev_idx_;
            bt_connected_ = false;
            bt_ready_ = false;
            active_dev_idx_ = -1;
            std::memset(active_mac_, 0, sizeof(active_mac_));
            has_first_report_ = false;
            neutral_verified_ = false;
            has_neutral_anchor_ = false;
            last_raw_neutral_ = false;
            prev_buttons_ = 0;
            latched_clicks_ = 0;
            bt_state_.resetToNeutralDisarmed();
            bt_state_.connected = false;
            bt_state_.transport = GamepadTransport::None;
            bt_state_.battery_pct = 255u;

            if (ops_ != nullptr && old_idx >= 0) {
                ops_->disconnectDevice(old_idx);
            }
        }
    }

    syncAllowlistAndScanning();
}

uint32_t LiteGamepadEngine::pairingRemainingMs(uint32_t now_ms) const {
    if (!pairing_active_) {
        return 0u;
    }
    const uint32_t elapsed = static_cast<uint32_t>(now_ms - pairing_start_ms_);
    if (elapsed >= kPairingWindowDurationMs) {
        return 0u;
    }
    return kPairingWindowDurationMs - elapsed;
}

bool LiteGamepadEngine::onDeviceDiscovered(const uint8_t mac[kPairedMacLen]) const {
    if (isZeroMac(mac)) {
        return false;
    }
    if (pairing_active_) {
        return true;
    }
    if (cfg_.lock_enabled != 0u) {
        if (!cfg_.hasPairedMac()) {
            return false;
        }
        return std::memcmp(mac, cfg_.paired_mac, kPairedMacLen) == 0;
    }
    return true;
}

bool LiteGamepadEngine::onDeviceConnected(int device_idx,
                                          const uint8_t mac[kPairedMacLen],
                                          GamepadTransport transport,
                                          uint32_t now_ms) {
    if (!onDeviceDiscovered(mac)) {
        if (ops_ != nullptr && device_idx >= 0) {
            ops_->disconnectDevice(device_idx);
        }
        return false;
    }

    if (bt_connected_ && active_dev_idx_ >= 0 && active_dev_idx_ != device_idx) {
        if (ops_ != nullptr) {
            ops_->disconnectDevice(active_dev_idx_);
        }
    }

    bt_connected_ = true;
    bt_ready_ = false;
    active_dev_idx_ = device_idx;
    std::memcpy(active_mac_, mac, kPairedMacLen);

    has_first_report_ = false;
    neutral_verified_ = false;
    has_neutral_anchor_ = false;
    last_raw_neutral_ = false;
    neutral_since_ms_ = 0;
    prev_buttons_ = 0;
    latched_clicks_ = 0;

    bt_state_.resetToNeutralDisarmed();
    bt_state_.connected = false;
    bt_state_.transport = transport;
    bt_state_.battery_pct = 255u;
    bt_state_.last_packet_ms = now_ms;
    return true;
}

bool LiteGamepadEngine::onDeviceReady(int device_idx,
                                      const uint8_t mac[kPairedMacLen],
                                      GamepadTransport transport,
                                      uint32_t now_ms) {
    if (!onDeviceDiscovered(mac)) {
        if (ops_ != nullptr && device_idx >= 0) {
            ops_->disconnectDevice(device_idx);
        }
        return false;
    }

    bt_connected_ = true;
    bt_ready_ = true;
    active_dev_idx_ = device_idx;
    std::memcpy(active_mac_, mac, kPairedMacLen);

    has_first_report_ = false;
    neutral_verified_ = false;
    has_neutral_anchor_ = false;
    last_raw_neutral_ = false;
    neutral_since_ms_ = 0;
    prev_buttons_ = 0;
    latched_clicks_ = 0;

    bt_state_.resetToNeutralDisarmed();
    bt_state_.connected = true;
    bt_state_.transport = transport;
    bt_state_.battery_pct = 255u;
    bt_state_.last_packet_ms = now_ms;

    if (pairing_active_) {
        std::memcpy(cfg_.paired_mac, mac, kPairedMacLen);
        cfg_.lock_enabled = 1u;
        pairing_active_ = false;

        if (ops_ != nullptr) {
            (void)ops_->persistPairedConfig(cfg_);
            ops_->allowlistRemoveAll();
            ops_->allowlistAddAddr(cfg_.paired_mac);
            ops_->allowlistSetEnabled(true);
        }
    }

    // Immediately stop scanning once 1 controller is ready to free 100% of 2.4 GHz airtime
    if (ops_ != nullptr) {
        ops_->stopScanning();
    }
    return true;
}

void LiteGamepadEngine::onDeviceDisconnected(int device_idx, uint32_t now_ms) {
    (void)now_ms;
    if (bt_connected_ && active_dev_idx_ >= 0 && device_idx >= 0 && device_idx != active_dev_idx_) {
        return;
    }

    bt_connected_ = false;
    bt_ready_ = false;
    active_dev_idx_ = -1;
    std::memset(active_mac_, 0, sizeof(active_mac_));

    has_first_report_ = false;
    neutral_verified_ = false;
    has_neutral_anchor_ = false;
    last_raw_neutral_ = false;
    neutral_since_ms_ = 0;
    prev_buttons_ = 0;
    latched_clicks_ = 0;

    bt_state_.resetToNeutralDisarmed();
    bt_state_.connected = false;
    bt_state_.transport = GamepadTransport::None;
    bt_state_.battery_pct = 255u;

    // Immediately resume scanning so allowlisted Xbox BLE or PlayStation controller auto-reconnects
    if (ops_ != nullptr) {
        ops_->startScanningAndAutoconnect();
    }
}

void LiteGamepadEngine::onControllerData(const RawBluepadControllerSample& sample, uint32_t now_ms) {
    if (!bt_connected_ || !bt_ready_) {
        return;
    }

    // ONLY place where last_packet_ms is recorded from an actual incoming HID report!
    bt_state_.last_packet_ms = now_ms;
    has_first_report_ = true;

    const bool inv_lx = (cfg_.axis_inv_mask & (1u << 0)) != 0;
    const bool inv_ly = (cfg_.axis_inv_mask & (1u << 1)) != 0;
    const bool inv_rx = (cfg_.axis_inv_mask & (1u << 2)) != 0;
    const bool inv_ry = (cfg_.axis_inv_mask & (1u << 3)) != 0;

    GamepadState norm{};
    norm.lx = normalizeBluepadAxis(sample.axis_x, cfg_.deadzone_pct, inv_lx);
    norm.ly = normalizeBluepadAxis(sample.axis_y, cfg_.deadzone_pct, inv_ly);
    norm.rx = normalizeBluepadAxis(sample.axis_rx, cfg_.deadzone_pct, inv_rx);
    norm.ry = normalizeBluepadAxis(sample.axis_ry, cfg_.deadzone_pct, inv_ry);
    norm.lt = normalizeBluepadTrigger(sample.brake);
    norm.rt = normalizeBluepadTrigger(sample.throttle);
    norm.buttons = mapBluepadButtonsToR2Mask(sample.buttons, sample.dpad, sample.misc_buttons);
    norm.battery_pct = normalizeBluepadBattery(sample.battery, sample.direct_pct_mode, sample.sony_ds_scale);
    norm.transport = sample.transport;
    norm.connected = true;
    norm.last_packet_ms = now_ms;

    bt_state_.transport = norm.transport;
    bt_state_.battery_pct = norm.battery_pct;

    const bool raw_neutral = isGamepadInputNeutral(norm);
    last_raw_neutral_ = raw_neutral;

    // 200 ms continuous neutral-stick anti-lurch check before arming on connect / recovery
    if (!neutral_verified_) {
        if (!raw_neutral) {
            has_neutral_anchor_ = false;
            prev_buttons_ = norm.buttons;
            bt_state_.resetToNeutralDisarmed();
            return;
        }
        if (!has_neutral_anchor_) {
            has_neutral_anchor_ = true;
            neutral_since_ms_ = now_ms;
        }
        if (static_cast<uint32_t>(now_ms - neutral_since_ms_) < kAntiLurchNeutralHoldMs) {
            prev_buttons_ = 0;
            bt_state_.resetToNeutralDisarmed();
            return;
        }
        neutral_verified_ = true;
        prev_buttons_ = 0;
    }

    const uint16_t rising = static_cast<uint16_t>(norm.buttons & static_cast<uint16_t>(~prev_buttons_));
    prev_buttons_ = norm.buttons;
    latched_clicks_ = static_cast<uint16_t>(latched_clicks_ | rising);

    bt_state_.lx = norm.lx;
    bt_state_.ly = norm.ly;
    bt_state_.rx = norm.rx;
    bt_state_.ry = norm.ry;
    bt_state_.lt = norm.lt;
    bt_state_.rt = norm.rt;
    bt_state_.buttons = norm.buttons;
    bt_state_.clicked_buttons = latched_clicks_;
    bt_state_.armed = true;
}

void LiteGamepadEngine::enterExclusivePairingWindow(uint32_t now_ms) {
    prev_lock_enabled_ = cfg_.lock_enabled;
    std::memcpy(prev_paired_mac_, cfg_.paired_mac, kPairedMacLen);

    pairing_active_ = true;
    pairing_start_ms_ = now_ms;

    const int old_dev_idx = active_dev_idx_;
    const bool had_connected = bt_connected_;

    bt_connected_ = false;
    bt_ready_ = false;
    active_dev_idx_ = -1;
    std::memset(active_mac_, 0, sizeof(active_mac_));
    has_first_report_ = false;
    neutral_verified_ = false;
    has_neutral_anchor_ = false;
    last_raw_neutral_ = false;
    prev_buttons_ = 0;
    latched_clicks_ = 0;
    bt_state_.resetToNeutralDisarmed();
    bt_state_.connected = false;
    bt_state_.transport = GamepadTransport::None;
    bt_state_.battery_pct = 255u;

    if (ops_ != nullptr) {
        if (had_connected && old_dev_idx >= 0) {
            ops_->disconnectDevice(old_dev_idx);
        }
        ops_->allowlistSetEnabled(false);
        ops_->startScanningAndAutoconnect();
    }
}

void LiteGamepadEngine::cancelPairingWindowAndRestore() {
    pairing_active_ = false;
    cfg_.lock_enabled = prev_lock_enabled_;
    std::memcpy(cfg_.paired_mac, prev_paired_mac_, kPairedMacLen);
    syncAllowlistAndScanning();
}

void LiteGamepadEngine::evaluateHop1WatchdogAndArming(uint32_t now_ms) {
    if (!bt_connected_ || !bt_ready_ || !has_first_report_) {
        bt_state_.resetToNeutralDisarmed();
        return;
    }

    const uint32_t age_ms = static_cast<uint32_t>(now_ms - bt_state_.last_packet_ms);
    const bool continuous_stream = (bt_state_.transport == GamepadTransport::BluetoothClassic);
    const bool non_neutral = !isGamepadInputNeutral(bt_state_) || !last_raw_neutral_;

    // Enforce <250ms (240ms) Hop-1 packet-freshness failsafe:
    //  - Continuous BR/EDR stream: any gap > 240 ms trips failsafe immediately.
    //  - BLE HOGP stream: any non-neutral stick/trigger/button state older than 240 ms
    //    trips failsafe immediately (while idle centered BLE links are guarded by the
    //    200 ms BLE Link-Layer supervision timeout -> onDeviceDisconnected).
    if ((continuous_stream || non_neutral) && age_ms > kHop1FreshnessTimeoutMs) {
        bt_state_.resetToNeutralDisarmed();
        latched_clicks_ = 0;
        prev_buttons_ = 0;
        neutral_verified_ = false;
        has_neutral_anchor_ = false;
        last_raw_neutral_ = false;
        return;
    }

    // Complete 200 ms neutral-stick anti-lurch check even if a BLE controller sent
    // an initial neutral packet and then sat silently centered.
    if (!neutral_verified_ && has_neutral_anchor_ && last_raw_neutral_) {
        if (!continuous_stream || age_ms <= kHop1FreshnessTimeoutMs) {
            if (static_cast<uint32_t>(now_ms - neutral_since_ms_) >= kAntiLurchNeutralHoldMs) {
                neutral_verified_ = true;
                prev_buttons_ = 0;
                bt_state_.armed = true;
            }
        }
    }
}

void LiteGamepadEngine::tick(uint32_t now_ms, bool raw_pair_pressed, bool is_armed) {
    if (pairing_active_ &&
        static_cast<uint32_t>(now_ms - pairing_start_ms_) >= kPairingWindowDurationMs) {
        cancelPairingWindowAndRestore();
    }

    const ButtonEvent ev = pair_btn_.update(now_ms, raw_pair_pressed, is_armed);
    if (!is_armed) {
        if (ev == ButtonEvent::LongHold) {
            enterExclusivePairingWindow(now_ms);
        } else if (ev == ButtonEvent::ShortPress) {
            pair_short_press_latched_ = true;
        }
    }

    evaluateHop1WatchdogAndArming(now_ms);
}

GamepadState LiteGamepadEngine::getLatestState(uint32_t now_ms, bool consume_clicks) {
    evaluateHop1WatchdogAndArming(now_ms);

    if (usb_override_active_) {
        if (!isGamepadInputNeutral(usb_state_) &&
            static_cast<uint32_t>(now_ms - usb_state_.last_packet_ms) > kHop1FreshnessTimeoutMs) {
            usb_state_.resetToNeutralDisarmed();
            usb_latched_clicks_ = 0;
            usb_prev_buttons_ = 0;
        }
        GamepadState out = usb_state_;
        out.clicked_buttons = usb_latched_clicks_;
        if (consume_clicks) {
            usb_latched_clicks_ = 0;
            usb_state_.clicked_buttons = 0;
        }
        return out;
    }

    GamepadState out = bt_state_;
    out.clicked_buttons = latched_clicks_;
    if (consume_clicks) {
        latched_clicks_ = 0;
        bt_state_.clicked_buttons = 0;
    }
    return out;
}

void LiteGamepadEngine::setUsbGamepadOverride(bool active,
                                              const GamepadState* usb_state,
                                              uint32_t now_ms) {
    if (!active || usb_state == nullptr || !usb_state->connected) {
        usb_override_active_ = false;
        usb_prev_buttons_ = 0;
        usb_latched_clicks_ = 0;
        usb_state_ = GamepadState{};
        return;
    }

    usb_override_active_ = true;
    const uint16_t rising =
        static_cast<uint16_t>(usb_state->buttons & static_cast<uint16_t>(~usb_prev_buttons_));
    usb_prev_buttons_ = usb_state->buttons;
    usb_latched_clicks_ = static_cast<uint16_t>(usb_latched_clicks_ | rising | usb_state->clicked_buttons);

    usb_state_ = *usb_state;
    usb_state_.transport = GamepadTransport::UsbHost;
    usb_state_.connected = true;
    if (usb_state_.last_packet_ms == 0u) {
        usb_state_.last_packet_ms = now_ms;
    }
    usb_state_.clicked_buttons = usb_latched_clicks_;
}

bool LiteGamepadEngine::consumePairShortPress() {
    const bool had = pair_short_press_latched_;
    pair_short_press_latched_ = false;
    return had;
}

}  // namespace r2mote
