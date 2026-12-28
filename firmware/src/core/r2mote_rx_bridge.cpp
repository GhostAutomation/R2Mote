#include "r2mote_rx_bridge.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace r2mote {

namespace {

int32_t absInt16(int16_t v) {
    const int32_t x = static_cast<int32_t>(v);
    return (x < 0) ? -x : x;
}

bool telemetrySemanticEqual(const DroidTelemetryState& a, const DroidTelemetryState& b) {
    return (a.online_boards_mask == b.online_boards_mask) &&
           (a.status_flags == b.status_flags) &&
           (a.rx_vin_mv == b.rx_vin_mv) &&
           (a.battery_left.pack10Bit() == b.battery_left.pack10Bit()) &&
           (a.battery_left.millivolts == b.battery_left.millivolts) &&
           (a.battery_right.pack10Bit() == b.battery_right.pack10Bit()) &&
           (a.battery_right.millivolts == b.battery_right.millivolts) &&
           (a.battery_dome.pack10Bit() == b.battery_dome.pack10Bit()) &&
           (a.battery_dome.millivolts == b.battery_dome.millivolts) &&
           (a.sound_playing == b.sound_playing) &&
           (a.sound_seq == b.sound_seq) &&
           (a.sound_bank == b.sound_bank) &&
           (a.sound_track == b.sound_track) &&
           (a.active_effect_id == b.active_effect_id) &&
           (a.fx_seq == b.fx_seq) &&
           (a.rumble_cmd == b.rumble_cmd) &&
           (a.rumble_seq == b.rumble_seq) &&
           (std::strcmp(a.flight_mode_label, b.flight_mode_label) == 0);
}

}  // namespace

// ---------------------------------------------------------------------------
// 1. Bit-Exact R2Btn <-> C2B5 ControllerButton & Analog Wire Codecs
// ---------------------------------------------------------------------------

uint16_t mapR2BtnMaskToC2B5CanMask(uint16_t r2_mask) {
    uint16_t out = 0u;
    if ((r2_mask & R2Btn::DpadUp) != 0u)    out |= C2B5CanBtn::DpadUp;
    if ((r2_mask & R2Btn::DpadDown) != 0u)  out |= C2B5CanBtn::DpadDown;
    if ((r2_mask & R2Btn::DpadLeft) != 0u)  out |= C2B5CanBtn::DpadLeft;
    if ((r2_mask & R2Btn::DpadRight) != 0u) out |= C2B5CanBtn::DpadRight;
    if ((r2_mask & R2Btn::A) != 0u)         out |= C2B5CanBtn::A;
    if ((r2_mask & R2Btn::B) != 0u)         out |= C2B5CanBtn::B;
    if ((r2_mask & R2Btn::X) != 0u)         out |= C2B5CanBtn::X;
    if ((r2_mask & R2Btn::Y) != 0u)         out |= C2B5CanBtn::Y;
    if ((r2_mask & R2Btn::LB) != 0u)        out |= C2B5CanBtn::LeftBumper;
    if ((r2_mask & R2Btn::RB) != 0u)        out |= C2B5CanBtn::RightBumper;
    if ((r2_mask & R2Btn::L3) != 0u)        out |= C2B5CanBtn::LeftStick;
    if ((r2_mask & R2Btn::R3) != 0u)        out |= C2B5CanBtn::RightStick;
    if ((r2_mask & R2Btn::AuxShare) != 0u)  out |= C2B5CanBtn::Share;
    if ((r2_mask & R2Btn::Menu) != 0u)      out |= C2B5CanBtn::Menu;
    if ((r2_mask & R2Btn::View) != 0u)      out |= C2B5CanBtn::View;
    if ((r2_mask & R2Btn::Guide) != 0u)     out |= C2B5CanBtn::Xbox;
    return out;
}

uint16_t mapC2B5CanMaskToR2BtnMask(uint16_t c2b5_mask) {
    uint16_t out = 0u;
    if ((c2b5_mask & C2B5CanBtn::DpadUp) != 0u)      out |= static_cast<uint16_t>(R2Btn::DpadUp);
    if ((c2b5_mask & C2B5CanBtn::DpadDown) != 0u)    out |= static_cast<uint16_t>(R2Btn::DpadDown);
    if ((c2b5_mask & C2B5CanBtn::DpadLeft) != 0u)    out |= static_cast<uint16_t>(R2Btn::DpadLeft);
    if ((c2b5_mask & C2B5CanBtn::DpadRight) != 0u)   out |= static_cast<uint16_t>(R2Btn::DpadRight);
    if ((c2b5_mask & C2B5CanBtn::A) != 0u)           out |= static_cast<uint16_t>(R2Btn::A);
    if ((c2b5_mask & C2B5CanBtn::B) != 0u)           out |= static_cast<uint16_t>(R2Btn::B);
    if ((c2b5_mask & C2B5CanBtn::X) != 0u)           out |= static_cast<uint16_t>(R2Btn::X);
    if ((c2b5_mask & C2B5CanBtn::Y) != 0u)           out |= static_cast<uint16_t>(R2Btn::Y);
    if ((c2b5_mask & C2B5CanBtn::LeftBumper) != 0u)  out |= static_cast<uint16_t>(R2Btn::LB);
    if ((c2b5_mask & C2B5CanBtn::RightBumper) != 0u) out |= static_cast<uint16_t>(R2Btn::RB);
    if ((c2b5_mask & C2B5CanBtn::LeftStick) != 0u)   out |= static_cast<uint16_t>(R2Btn::L3);
    if ((c2b5_mask & C2B5CanBtn::RightStick) != 0u)  out |= static_cast<uint16_t>(R2Btn::R3);
    if ((c2b5_mask & C2B5CanBtn::Share) != 0u)       out |= static_cast<uint16_t>(R2Btn::AuxShare);
    if ((c2b5_mask & C2B5CanBtn::Menu) != 0u)        out |= static_cast<uint16_t>(R2Btn::Menu);
    if ((c2b5_mask & C2B5CanBtn::View) != 0u)        out |= static_cast<uint16_t>(R2Btn::View);
    if ((c2b5_mask & C2B5CanBtn::Xbox) != 0u)        out |= static_cast<uint16_t>(R2Btn::Guide);
    return out;
}

uint8_t encodeStickAxisToC2B5Byte(int16_t axis) {
    if (axis == 0) {
        return C2B5Wire::kStickNeutralByte;  // 127u -> exact 0.0f in CanProtocol.h
    }
    const int32_t clamped = std::max<int32_t>(-32767, std::min<int32_t>(32767, axis));
    // Exact integer equivalent of static_cast<uint8_t>(((clamped / 32767.0f) + 1.0f) * 127.5f)
    const int32_t scaled = ((clamped + 32767) * 255) / 65534;
    return static_cast<uint8_t>(std::max<int32_t>(0, std::min<int32_t>(255, scaled)));
}

float decodeC2B5ByteToStickFloat(uint8_t raw) {
    if (raw == C2B5Wire::kStickNeutralByte) {
        return 0.0f;
    }
    if (raw < C2B5Wire::kStickNeutralByte) {
        return (static_cast<float>(raw) - 127.0f) / 127.0f;
    }
    return (static_cast<float>(raw) - 127.0f) / 128.0f;
}

uint8_t encodeTriggerToC2B5Byte(uint16_t trigger_10bit) {
    const uint32_t clamped = std::min<uint32_t>(1023u, trigger_10bit);
    return static_cast<uint8_t>((clamped * 255u) / 1023u);
}

uint8_t encodeC2B5LinkFlags(bool connected, bool failsafe, uint8_t rf_lq_pct) {
    const uint8_t clamped_lq = std::min<uint8_t>(rf_lq_pct, 100u);
    const uint8_t lq_half = static_cast<uint8_t>((clamped_lq / 2u) & 0x3Fu);
    uint8_t flags = static_cast<uint8_t>(lq_half << C2B5Wire::kLinkQualityShift);
    if (connected) {
        flags = static_cast<uint8_t>(flags | C2B5Wire::kLinkFlagConnected);
    }
    if (failsafe) {
        flags = static_cast<uint8_t>(flags | C2B5Wire::kLinkFlagFailsafe);
    }
    return flags;
}

Can20AFrame buildC2B5BoardAnnounceFrame(uint8_t board_id, uint8_t status) {
    Can20AFrame f{};
    f.id = C2B5Can::kCanIdBoardAnnounce;
    f.dlc = C2B5Wire::kBoardAnnounceDlc;
    f.data[0] = board_id;
    f.data[1] = status;
    return f;
}

bool shouldReplyToBoardCheckFrame(const Can20AFrame& frame, uint8_t self_board_id) {
    if (frame.rtr || frame.id != C2B5Can::kCanIdBoardCheck) {
        return false;
    }
    if (frame.dlc == 0u) {
        return true;  // Broadcast check from Kernel BoardMonitor
    }
    return frame.data[0] == self_board_id;
}

Can20AFrame buildC2B5ControllerStateFrame(uint16_t r2_buttons,
                                          uint16_t r2_clicked_buttons,
                                          uint8_t pad_battery_pct,
                                          bool connected,
                                          bool failsafe,
                                          uint8_t rf_lq_pct) {
    const uint16_t c2b5_btns = mapR2BtnMaskToC2B5CanMask(r2_buttons);
    const uint16_t c2b5_clicks = mapR2BtnMaskToC2B5CanMask(r2_clicked_buttons);
    const uint8_t bat =
        (pad_battery_pct <= 100u || pad_battery_pct == C2B5Wire::kUnknownPadBatteryPct)
            ? pad_battery_pct
            : C2B5Wire::kUnknownPadBatteryPct;

    Can20AFrame f{};
    f.id = C2B5Can::kCanIdControllerState;
    f.dlc = C2B5Wire::kControllerStateDlc;
    f.data[0] = static_cast<uint8_t>(c2b5_btns & 0xFFu);
    f.data[1] = static_cast<uint8_t>((c2b5_btns >> 8u) & 0xFFu);
    f.data[2] = static_cast<uint8_t>(c2b5_clicks & 0xFFu);
    f.data[3] = static_cast<uint8_t>((c2b5_clicks >> 8u) & 0xFFu);
    f.data[4] = bat;
    f.data[5] = encodeC2B5LinkFlags(connected, failsafe, rf_lq_pct);
    return f;
}

Can20AFrame buildC2B5ControllerAnalogFrame(int16_t lx,
                                           int16_t ly,
                                           int16_t rx,
                                           int16_t ry,
                                           uint16_t lt,
                                           uint16_t rt) {
    Can20AFrame f{};
    f.id = C2B5Can::kCanIdControllerAnalog;
    f.dlc = C2B5Wire::kControllerAnalogDlc;
    f.data[0] = encodeStickAxisToC2B5Byte(lx);
    f.data[1] = encodeStickAxisToC2B5Byte(ly);
    f.data[2] = encodeStickAxisToC2B5Byte(rx);
    f.data[3] = encodeStickAxisToC2B5Byte(ry);
    f.data[4] = encodeTriggerToC2B5Byte(lt);
    f.data[5] = encodeTriggerToC2B5Byte(rt);
    return f;
}

// ---------------------------------------------------------------------------
// 2. R2Mote RX Control Phase, <250 ms Failsafe, 200 ms Anti-Lurch, & CAN Snooper
// ---------------------------------------------------------------------------

void RxCanBridgeEngine::init(const R2MoteConfig& cfg, uint32_t now_ms) {
    cfg_ = cfg;
    phase_ = RxControlPhase::AwaitingInitialLink;
    ever_linked_ = false;

    neutral_timer_running_ = false;
    neutral_since_ms_ = now_ms;

    announce_pending_ = true;
    ever_sent_controller_ = false;
    last_sent_connected_ = false;
    last_sent_failsafe_ = true;
    last_controller_tx_ms_ = now_ms;
    prev_active_buttons_ = 0u;
    seed_buttons_on_entry_ = true;
    pending_r2_clicks_ = 0u;

    state_frames_emitted_ = 0u;
    announce_frames_emitted_ = 0u;

    std::memset(node_seen_, 0, sizeof(node_seen_));
    std::memset(node_last_ms_, 0, sizeof(node_last_ms_));
    node_seen_[C2B5Can::kBoardIdR2MoteRx] = true;
    node_last_ms_[C2B5Can::kBoardIdR2MoteRx] = now_ms;
    expected_boards_mask_ = static_cast<uint16_t>(1u << C2B5Can::kBoardIdR2MoteRx);

    kernel_310_seen_ = false;
    kernel_310_active_ = false;
    kernel_310_last_ms_ = 0u;
    kernel_310_boards_mask_ = 0u;
    kernel_310_raw_flags_ = 0u;

    std::memset(bat_last_ms_, 0, sizeof(bat_last_ms_));

    telemetry_ = DroidTelemetryState{};
    telemetry_.online_boards_mask = expected_boards_mask_;
    telemetry_.status_flags = C2B5Wire::kTelemFlagFailsafe;
    std::snprintf(telemetry_.flight_mode_label, sizeof(telemetry_.flight_mode_label), "%s", "FAILSAFE");
    telemetry_.last_update_ms = now_ms;

    last_notified_telemetry_ = DroidTelemetryState{};
    telemetry_dirty_ = true;
}

void RxCanBridgeEngine::applyConfig(const R2MoteConfig& updated_cfg, uint32_t now_ms) {
    (void)now_ms;
    cfg_ = updated_cfg;
}

void RxCanBridgeEngine::setRxVinMillivolts(uint16_t rx_vin_mv, uint32_t now_ms) {
    if (telemetry_.rx_vin_mv != rx_vin_mv) {
        telemetry_.rx_vin_mv = rx_vin_mv;
        telemetry_.last_update_ms = now_ms;
        telemetry_dirty_ = true;
    }
}

bool RxCanBridgeEngine::isInputWithinNeutralDeadzone(const GamepadState& gp) const {
    const uint8_t dz_pct = std::min<uint8_t>(cfg_.deadzone_pct, 30u);
    // Minimum 2% (~655 / 32767) neutral window so 1-LSB CRSF quantization never blocks re-arming
    const int32_t stick_dz = std::max<int32_t>(
        655, (static_cast<int32_t>(dz_pct) * 32767 + 50) / 100);
    // 5% trigger neutral deadzone (51 / 1023), matching C2B5 kTriggerNeutralDeadzone = 0.05f
    constexpr uint16_t kTriggerNeutralMax = 51u;

    return (absInt16(gp.lx) <= stick_dz) &&
           (absInt16(gp.ly) <= stick_dz) &&
           (absInt16(gp.rx) <= stick_dz) &&
           (absInt16(gp.ry) <= stick_dz) &&
           (gp.lt <= kTriggerNeutralMax) &&
           (gp.rt <= kTriggerNeutralMax);
}

void RxCanBridgeEngine::onCanFrameReceived(const Can20AFrame& frame, uint32_t now_ms) {
    if (frame.rtr) {
        return;
    }

    if (shouldReplyToBoardCheckFrame(frame, C2B5Can::kBoardIdR2MoteRx)) {
        announce_pending_ = true;
        return;
    }

    // 1. 0x010 kCanIdBoardAnnounce: [boardId:u8, status:u8]
    if (frame.id == C2B5Can::kCanIdBoardAnnounce && frame.dlc >= 1u) {
        const uint8_t board_id = frame.data[0];
        const bool status_ok = (frame.dlc == 1u) || (frame.data[1] != 0u);
        if (board_id < 16u && status_ok) {
            node_seen_[board_id] = true;
            node_last_ms_[board_id] = now_ms;
            expected_boards_mask_ = static_cast<uint16_t>(
                expected_boards_mask_ | static_cast<uint16_t>(1u << board_id));
            recomputeDerivedTelemetry(now_ms);
        }
        return;
    }

    // 2. 0x300 kCanIdBatteryState: [batteryId:u8 (0=L,1=R,2=Dome), level:u8 (0..2), pct?:u8, mV?:u16le]
    if (frame.id == C2B5Can::kCanIdBatteryState &&
        frame.dlc >= C2B5Wire::kBatteryStateMinDlc) {
        const uint8_t bat_id = frame.data[0];
        const uint8_t level = frame.data[1];
        if (bat_id > 2u || level > 3u) {
            return;
        }

        BatteryPackTelemetry pack{};
        pack.present = true;
        pack.level = level;
        pack.pct = C2B5Wire::kUnknownPackTelemetryPct;
        pack.millivolts = 0u;

        if (frame.dlc >= C2B5Wire::kBatteryStatePctDlc) {
            const uint8_t raw_pct = frame.data[2];
            pack.pct = (raw_pct <= 100u || raw_pct == C2B5Wire::kUnknownPackTelemetryPct)
                           ? raw_pct
                           : C2B5Wire::kUnknownPackTelemetryPct;
        }
        if (frame.dlc >= C2B5Wire::kBatteryStateExtDlc) {
            pack.millivolts = static_cast<uint16_t>(
                frame.data[3] | (static_cast<uint16_t>(frame.data[4]) << 8u));
        }

        bat_last_ms_[bat_id] = now_ms;
        if (bat_id == 0u) {
            telemetry_.battery_left = pack;
        } else if (bat_id == 1u) {
            telemetry_.battery_right = pack;
        } else {
            telemetry_.battery_dome = pack;
        }
        telemetry_.last_update_ms = now_ms;
        recomputeDerivedTelemetry(now_ms);
        return;
    }

    // 3. 0x310 kCanIdDroidTelemetry (8 bytes from C2B5 Kernel)
    if (frame.id == C2B5Can::kCanIdDroidTelemetry &&
        frame.dlc >= C2B5Wire::kDroidTelemetryDlc) {
        kernel_310_seen_ = true;
        kernel_310_active_ = true;
        kernel_310_last_ms_ = now_ms;
        kernel_310_boards_mask_ = frame.data[0];
        kernel_310_raw_flags_ = frame.data[1];

        node_seen_[0] = true;  // Kernel (BoardId::Kernel = 0)
        node_last_ms_[0] = now_ms;
        expected_boards_mask_ = static_cast<uint16_t>(
            expected_boards_mask_ |
            static_cast<uint16_t>(kernel_310_boards_mask_) |
            static_cast<uint16_t>(1u << 0) |
            static_cast<uint16_t>(1u << C2B5Can::kBoardIdR2MoteRx));

        telemetry_.active_effect_id = frame.data[2];
        telemetry_.fx_seq = frame.data[3];
        const uint8_t rcmd = frame.data[4];
        telemetry_.rumble_cmd = (rcmd <= 4u)
                                    ? static_cast<RumbleNotifyPattern>(rcmd)
                                    : RumbleNotifyPattern::None;
        telemetry_.rumble_seq = frame.data[5];
        telemetry_.last_update_ms = now_ms;
        recomputeDerivedTelemetry(now_ms);
        return;
    }

    // 4. 0x311 kCanIdSoundTelemetry (4 bytes from C2B5 Kernel)
    if (frame.id == C2B5Can::kCanIdSoundTelemetry &&
        frame.dlc >= C2B5Wire::kSoundTelemetryDlc) {
        const uint8_t play_and_seq = frame.data[0];
        telemetry_.sound_playing = (play_and_seq & 0x01u) != 0u;
        telemetry_.sound_seq = static_cast<uint8_t>((play_and_seq >> 1u) & 0x7Fu);
        telemetry_.sound_bank = frame.data[1];
        telemetry_.sound_track = static_cast<uint16_t>(
            frame.data[2] | (static_cast<uint16_t>(frame.data[3]) << 8u));
        telemetry_.last_update_ms = now_ms;
        recomputeDerivedTelemetry(now_ms);
    }
}

void RxCanBridgeEngine::evaluateControlState(uint32_t now_ms,
                                             const CrsfRxControlSnapshot& snap) {
    const uint32_t fs_limit_ms =
        std::max<uint16_t>(150u, std::min<uint16_t>(1000u, cfg_.fs_timeout_ms));

    const bool has_valid_armed_frame =
        !snap.failsafe_active &&
        snap.gamepad.armed &&
        (snap.rc_frames_received > 0u || snap.gamepad.last_packet_ms > 0u) &&
        (now_ms < snap.gamepad.last_packet_ms ||
         static_cast<uint32_t>(now_ms - snap.gamepad.last_packet_ms) < fs_limit_ms);

    if (!has_valid_armed_frame) {
        phase_ = ever_linked_ ? RxControlPhase::Failsafe : RxControlPhase::AwaitingInitialLink;
        neutral_timer_running_ = false;
        pending_r2_clicks_ = 0u;
        prev_active_buttons_ = 0u;
        seed_buttons_on_entry_ = true;
        return;
    }

    ever_linked_ = true;

    // Accumulate rising-edge button clicks while link is healthy (seed pre-held buttons on entry
    // so buttons held across link recovery never synthesize false rising clicks)
    if (seed_buttons_on_entry_) {
        prev_active_buttons_ = static_cast<uint16_t>(
            snap.gamepad.buttons & static_cast<uint16_t>(~snap.gamepad.clicked_buttons));
        seed_buttons_on_entry_ = false;
    }
    const uint16_t inferred_rising = static_cast<uint16_t>(
        snap.gamepad.buttons & static_cast<uint16_t>(~prev_active_buttons_));
    prev_active_buttons_ = snap.gamepad.buttons;
    pending_r2_clicks_ = static_cast<uint16_t>(
        pending_r2_clicks_ | snap.gamepad.clicked_buttons | inferred_rising);

    if (phase_ == RxControlPhase::AwaitingInitialLink ||
        phase_ == RxControlPhase::Failsafe) {
        phase_ = RxControlPhase::AntiLurchHold;
        if (isInputWithinNeutralDeadzone(snap.gamepad)) {
            neutral_timer_running_ = true;
            neutral_since_ms_ = now_ms;
        } else {
            neutral_timer_running_ = false;
        }
        return;
    }

    if (phase_ == RxControlPhase::AntiLurchHold) {
        if (!isInputWithinNeutralDeadzone(snap.gamepad)) {
            // Deflecting any stick or trigger before 200 ms completes resets the 200 ms timer!
            neutral_timer_running_ = false;
            return;
        }
        if (!neutral_timer_running_) {
            neutral_timer_running_ = true;
            neutral_since_ms_ = now_ms;
            return;
        }
        if (static_cast<uint32_t>(now_ms - neutral_since_ms_) >= C2B5Wire::kAntiLurchNeutralMs) {
            phase_ = RxControlPhase::ActiveDriving;
        }
    }
}

void RxCanBridgeEngine::recomputeDerivedTelemetry(uint32_t now_ms) {
    // 1. Expire snooped 0x010 CAN nodes (> 5,000 ms) while keeping self (BoardId::R2MoteRx = 4) online
    node_seen_[C2B5Can::kBoardIdR2MoteRx] = true;
    node_last_ms_[C2B5Can::kBoardIdR2MoteRx] = now_ms;

    uint16_t snooped_mask = static_cast<uint16_t>(1u << C2B5Can::kBoardIdR2MoteRx);
    uint16_t newer_than_kernel_mask = 0u;
    for (uint8_t b = 0u; b < 16u; ++b) {
        if (b == C2B5Can::kBoardIdR2MoteRx) {
            continue;
        }
        if (node_seen_[b]) {
            if (static_cast<uint32_t>(now_ms - node_last_ms_[b]) <= C2B5Wire::kNodeOfflineTimeoutMs) {
                snooped_mask = static_cast<uint16_t>(snooped_mask | static_cast<uint16_t>(1u << b));
                if (kernel_310_active_ &&
                    static_cast<int32_t>(node_last_ms_[b] - kernel_310_last_ms_) > 0) {
                    newer_than_kernel_mask = static_cast<uint16_t>(
                        newer_than_kernel_mask | static_cast<uint16_t>(1u << b));
                }
            } else {
                node_seen_[b] = false;
            }
        }
    }

    if (kernel_310_active_ &&
        static_cast<uint32_t>(now_ms - kernel_310_last_ms_) > C2B5Wire::kNodeOfflineTimeoutMs) {
        kernel_310_active_ = false;
    }

    if (kernel_310_active_) {
        telemetry_.online_boards_mask = static_cast<uint16_t>(
            static_cast<uint16_t>(kernel_310_boards_mask_) |
            newer_than_kernel_mask |
            static_cast<uint16_t>(1u << C2B5Can::kBoardIdR2MoteRx) |
            (snooped_mask & 0xFF00u));
    } else {
        telemetry_.online_boards_mask = snooped_mask;
    }

    // 2. Expire silent 0x300 battery packs (> 5,000 ms per kBatteryStateTimeoutMs)
    BatteryPackTelemetry* packs[3] = {
        &telemetry_.battery_left,
        &telemetry_.battery_right,
        &telemetry_.battery_dome,
    };
    for (int i = 0; i < 3; ++i) {
        if (packs[i]->present &&
            static_cast<uint32_t>(now_ms - bat_last_ms_[i]) > C2B5Wire::kBatteryStateTimeoutMs) {
            *packs[i] = BatteryPackTelemetry{};
            telemetry_.last_update_ms = now_ms;
        }
    }

    // 3. Map 0x310 statusFlags + battery/CAN alarmLevel into 0x5200 status_flags
    const bool rx_fs = failsafeActive();
    const bool droid_drive_en =
        kernel_310_active_ && ((kernel_310_raw_flags_ & C2B5Wire::kCanDroidStatusDriveEnabled) != 0u);
    const bool droid_fs =
        rx_fs || (kernel_310_active_ && ((kernel_310_raw_flags_ & C2B5Wire::kCanDroidStatusFailsafe) != 0u));
    const bool droid_chg =
        kernel_310_active_ && ((kernel_310_raw_flags_ & C2B5Wire::kCanDroidStatusChargingMode) != 0u);
    const bool droid_snd_ready =
        kernel_310_active_ && ((kernel_310_raw_flags_ & C2B5Wire::kCanDroidStatusSoundReady) != 0u);

    const bool any_bat_low =
        (telemetry_.battery_left.present && (telemetry_.battery_left.level & 0x03u) == 0u) ||
        (telemetry_.battery_right.present && (telemetry_.battery_right.level & 0x03u) == 0u) ||
        (telemetry_.battery_dome.present && (telemetry_.battery_dome.level & 0x03u) == 0u);

    const bool any_bat_crit =
        (telemetry_.battery_left.present && telemetry_.battery_left.pct <= 10u) ||
        (telemetry_.battery_right.present && telemetry_.battery_right.pct <= 10u) ||
        (telemetry_.battery_dome.present && telemetry_.battery_dome.pct <= 10u);

    const uint16_t missing_boards = static_cast<uint16_t>(
        expected_boards_mask_ & static_cast<uint16_t>(~telemetry_.online_boards_mask));
    const bool kernel_dropped = kernel_310_seen_ && !kernel_310_active_;

    uint8_t alarm_level = 0u;
    if (kernel_dropped || any_bat_crit) {
        alarm_level = 2u;  // Critical
    } else if (any_bat_low || missing_boards != 0u) {
        alarm_level = 1u;  // Warning
    }

    uint8_t out_flags = 0u;
    if (droid_drive_en && !droid_fs) out_flags |= C2B5Wire::kTelemFlagArmed;
    if (droid_fs)                    out_flags |= C2B5Wire::kTelemFlagFailsafe;
    if (droid_chg)                   out_flags |= C2B5Wire::kTelemFlagCharging;
    out_flags |= static_cast<uint8_t>((alarm_level & 0x03u) << C2B5Wire::kTelemAlarmShift);
    if (droid_snd_ready)             out_flags |= C2B5Wire::kTelemFlagSoundReady;
    telemetry_.status_flags = out_flags;

    // 4. Concise <= 16-char ASCII label for CRSF 0x21 FLIGHT_MODE
    if (droid_fs) {
        std::snprintf(telemetry_.flight_mode_label, sizeof(telemetry_.flight_mode_label), "%s", "FAILSAFE");
    } else if (droid_chg) {
        std::snprintf(telemetry_.flight_mode_label, sizeof(telemetry_.flight_mode_label), "%s", "CHG");
    } else if (droid_drive_en) {
        if (telemetry_.active_effect_id != 0u) {
            std::snprintf(telemetry_.flight_mode_label,
                          sizeof(telemetry_.flight_mode_label),
                          "ARM FX#%u",
                          static_cast<unsigned>(telemetry_.active_effect_id));
        } else {
            std::snprintf(telemetry_.flight_mode_label, sizeof(telemetry_.flight_mode_label), "%s", "ARMED");
        }
    } else if (phase_ == RxControlPhase::AntiLurchHold) {
        std::snprintf(telemetry_.flight_mode_label, sizeof(telemetry_.flight_mode_label), "%s", "HOLD");
    } else if (kernel_310_active_) {
        if (telemetry_.active_effect_id != 0u) {
            std::snprintf(telemetry_.flight_mode_label,
                          sizeof(telemetry_.flight_mode_label),
                          "IDLE FX#%u",
                          static_cast<unsigned>(telemetry_.active_effect_id));
        } else {
            std::snprintf(telemetry_.flight_mode_label, sizeof(telemetry_.flight_mode_label), "%s", "IDLE");
        }
    } else {
        std::snprintf(telemetry_.flight_mode_label, sizeof(telemetry_.flight_mode_label), "%s", "DISARMED");
    }

    if (!telemetrySemanticEqual(telemetry_, last_notified_telemetry_)) {
        telemetry_dirty_ = true;
    }
}

void RxCanBridgeEngine::tick(uint32_t now_ms,
                             const CrsfRxControlSnapshot& crsf_snap,
                             CanTransmitCallback tx_cb,
                             void* user_ctx) {
    evaluateControlState(now_ms, crsf_snap);
    recomputeDerivedTelemetry(now_ms);

    // 1. Emit pending 0x010 BoardAnnounce ([0x04, 0x01]) on boot or in reply to 0x011 BoardCheck
    if (announce_pending_) {
        const Can20AFrame ann = buildC2B5BoardAnnounceFrame();
        const bool sent = (tx_cb == nullptr) ? true : tx_cb(ann, user_ctx);
        if (sent) {
            announce_pending_ = false;
            ++announce_frames_emitted_;
        }
    }

    // 2. Continuous 50 Hz (20 ms) / 100 Hz (10 ms) + rising-edge click 0x100 & 0x101 broadcast
    const uint32_t period_ms = (cfg_.can_rate_hz >= 100u) ? 10u : 20u;
    const bool is_failsafe = failsafeActive();
    const bool is_connected = !is_failsafe;

    const uint32_t elapsed_ms = static_cast<uint32_t>(now_ms - last_controller_tx_ms_);
    const bool state_edge_due =
        !ever_sent_controller_ ||
        (is_connected != last_sent_connected_) ||
        (is_failsafe != last_sent_failsafe_);
    const bool click_edge_due =
        is_connected &&
        (pending_r2_clicks_ != 0u) &&
        (elapsed_ms >= C2B5Wire::kMinClickEdgeIntervalMs);
    const bool periodic_due = (elapsed_ms >= period_ms);

    if (!state_edge_due && !click_edge_due && !periodic_due) {
        return;
    }

    uint16_t out_r2_buttons = 0u;
    uint16_t out_r2_clicks = 0u;
    uint8_t out_pad_bat = C2B5Wire::kUnknownPadBatteryPct;
    const uint8_t out_lq = crsf_snap.rf_lq_pct;

    int16_t out_lx = 0;
    int16_t out_ly = 0;
    int16_t out_rx = 0;
    int16_t out_ry = 0;
    uint16_t out_lt = 0u;
    uint16_t out_rt = 0u;

    if (is_connected) {
        out_r2_buttons = crsf_snap.gamepad.buttons;
        out_r2_clicks = pending_r2_clicks_;
        out_pad_bat = crsf_snap.gamepad.battery_pct;

        if (phase_ == RxControlPhase::ActiveDriving) {
            out_lx = crsf_snap.gamepad.lx;
            out_ly = crsf_snap.gamepad.ly;
            out_rx = crsf_snap.gamepad.rx;
            out_ry = crsf_snap.gamepad.ry;
            out_lt = crsf_snap.gamepad.lt;
            out_rt = crsf_snap.gamepad.rt;
        }
        // In AntiLurchHold, motion outputs (lx, ly, rx, ry, lt, rt) stay strictly at neutral!
    }

    const Can20AFrame state_frame = buildC2B5ControllerStateFrame(
        out_r2_buttons, out_r2_clicks, out_pad_bat, is_connected, is_failsafe, out_lq);
    const Can20AFrame analog_frame = buildC2B5ControllerAnalogFrame(
        out_lx, out_ly, out_rx, out_ry, out_lt, out_rt);

    const bool state_ok = (tx_cb == nullptr) ? true : tx_cb(state_frame, user_ctx);
    if (state_ok) {
        if (tx_cb != nullptr) {
            (void)tx_cb(analog_frame, user_ctx);
        }
        ever_sent_controller_ = true;
        last_sent_connected_ = is_connected;
        last_sent_failsafe_ = is_failsafe;
        last_controller_tx_ms_ = now_ms;
        pending_r2_clicks_ = 0u;  // Clear clicked mask once 0x100 is queued!
        ++state_frames_emitted_;
    }
}

LedPattern RxCanBridgeEngine::recommendedLedPattern(bool rf_linked) const {
    if (!failsafeActive()) {
        return LedPattern::LinkedArmed;
    }
    if (ever_linked_ || rf_linked) {
        return LedPattern::FailsafeFastBlink;
    }
    return LedPattern::DisarmedSearching;
}

bool RxCanBridgeEngine::consumeTelemetryDirty() {
    if (!telemetry_dirty_) {
        return false;
    }
    telemetry_dirty_ = false;
    last_notified_telemetry_ = telemetry_;
    return true;
}

}  // namespace r2mote
