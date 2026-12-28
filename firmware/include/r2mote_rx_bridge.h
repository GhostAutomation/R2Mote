#pragma once

#include <cstddef>
#include <cstdint>

#include "r2mote_crsf_link.h"
#include "r2mote_led.h"
#include "r2mote_nvs.h"
#include "r2mote_types.h"

// Portable, Deterministic, Zero-Heap R2Mote RX CAN Bridge, <250 ms Hop-2 Failsafe,
// 200 ms Neutral Anti-Lurch Recovery, & C2B5 Telemetry Snooping Engine (Issue #16)
// Authoritative References:
//   - ADR 0004 (Two-Hop End-to-End Failsafe & 200 ms Anti-Lurch Re-Arming)
//   - ADR 0005 (CRSF 0x80 sub-type 0xF2 slots 0x5200..0x5205 & 0x21 FLIGHT_MODE)
//   - ADR 0006 (C2B5 Native CAN Integration: BoardId::R2MoteRx = 4, 50 Hz + edge 0x100/0x101)
//   - GhostAutomation/C2B5 libs/firmware/can-protocol/src/CanProtocol.h (bit-exact wire contract)

namespace r2mote {

// Standard 11-bit CAN 2.0A frame (0..8 data bytes)
struct Can20AFrame {
    uint16_t id = 0;
    uint8_t dlc = 0;
    uint8_t data[8] = {};
    bool rtr = false;
};

// Exact C2B5 CAN wire constants (verified against GhostAutomation/C2B5 CanProtocol.h)
namespace C2B5Wire {
constexpr uint8_t kBoardStatusOk                = 0x01u;
constexpr uint8_t kStickNeutralByte             = 127u;   // controllerByteToStick(127) == exact 0.0f
constexpr uint8_t kUnknownPadBatteryPct         = 255u;
constexpr uint8_t kUnknownPackTelemetryPct      = 127u;

constexpr uint8_t kControllerStateDlc           = 6u;
constexpr uint8_t kControllerAnalogDlc          = 6u;
constexpr uint8_t kBoardAnnounceDlc             = 2u;
constexpr uint8_t kBatteryStateMinDlc           = 2u;
constexpr uint8_t kBatteryStatePctDlc           = 3u;
constexpr uint8_t kBatteryStateExtDlc           = 5u;
constexpr uint8_t kDroidTelemetryDlc            = 8u;
constexpr uint8_t kSoundTelemetryDlc            = 4u;

constexpr uint8_t kLinkFlagConnected            = 0x01u;  // bit0
constexpr uint8_t kLinkFlagFailsafe             = 0x02u;  // bit1
constexpr uint8_t kLinkQualityShift             = 2u;     // bits[7:2] = (lq_pct / 2) & 0x3F

// C2B5 0x310 statusFlags input bits (CanProtocol.h)
constexpr uint8_t kCanDroidStatusDriveEnabled   = 0x01u;
constexpr uint8_t kCanDroidStatusFailsafe       = 0x02u;
constexpr uint8_t kCanDroidStatusChargingMode   = 0x04u;
constexpr uint8_t kCanDroidStatusSoundReady     = 0x08u;

// R2Mote 0x5200 status_flags output bits (ADR 0005 & r2mote_rumble.cpp)
constexpr uint8_t kTelemFlagArmed               = 0x01u;  // bit0
constexpr uint8_t kTelemFlagFailsafe            = 0x02u;  // bit1
constexpr uint8_t kTelemFlagCharging            = 0x04u;  // bit2
constexpr uint8_t kTelemAlarmShift              = 3u;     // bits[4:3]: 0=None, 1=Warn, 2=Crit
constexpr uint8_t kTelemFlagSoundReady          = 0x20u;  // bit5 (reserved non-alarm flag)

constexpr uint32_t kNodeOfflineTimeoutMs        = 5000u;  // kBoardOfflineTimeoutMs
constexpr uint32_t kBatteryStateTimeoutMs       = 5000u;  // kBatteryStateTimeoutMs
constexpr uint32_t kAntiLurchNeutralMs          = 200u;   // Continuous neutral hold before unlock
constexpr uint32_t kMinClickEdgeIntervalMs      = 2u;     // Minimal 2 ms inter-burst edge guard
}  // namespace C2B5Wire

// Exact bit masks for c2b5::proto::ControllerButton in GhostAutomation/C2B5 CanProtocol.h
namespace C2B5CanBtn {
constexpr uint16_t DpadUp      = (1u << 0);
constexpr uint16_t DpadDown    = (1u << 1);
constexpr uint16_t DpadLeft    = (1u << 2);
constexpr uint16_t DpadRight   = (1u << 3);
constexpr uint16_t A           = (1u << 4);
constexpr uint16_t B           = (1u << 5);
constexpr uint16_t X           = (1u << 6);
constexpr uint16_t Y           = (1u << 7);
constexpr uint16_t LeftBumper  = (1u << 8);
constexpr uint16_t RightBumper = (1u << 9);
constexpr uint16_t LeftStick   = (1u << 10);
constexpr uint16_t RightStick  = (1u << 11);
constexpr uint16_t Share       = (1u << 12);  // Xbox Series Share / Capture (R2Btn::AuxShare)
constexpr uint16_t Menu        = (1u << 13);  // Xbox Menu / Options         (R2Btn::Menu)
constexpr uint16_t View        = (1u << 14);  // Xbox View / Create          (R2Btn::View)
constexpr uint16_t Xbox        = (1u << 15);  // Xbox Guide / PS             (R2Btn::Guide)
}  // namespace C2B5CanBtn

// ---------------------------------------------------------------------------
// 1. Bit-Exact R2Btn <-> C2B5 ControllerButton & Analog Wire Codecs
// ---------------------------------------------------------------------------

// Translates internal R2Mote 16-bit R2Btn mask -> C2B5 0x100 ControllerButton mask.
uint16_t mapR2BtnMaskToC2B5CanMask(uint16_t r2_mask);

// Exact inverse: C2B5 0x100 ControllerButton mask -> internal R2Mote 16-bit R2Btn mask.
uint16_t mapC2B5CanMaskToR2BtnMask(uint16_t c2b5_mask);

// Encodes normalized stick (-32767..+32767) -> 0..255 matching C2B5 controllerStickToByte:
//   -32767 -> 0 (-1.0f), 0 -> 127 (exact 0.0f), +32767 -> 255 (+1.0f).
uint8_t encodeStickAxisToC2B5Byte(int16_t axis);

// Reference decoder matching C2B5 CanProtocol.h controllerByteToStick(raw).
float decodeC2B5ByteToStickFloat(uint8_t raw);

// Encodes 10-bit proportional trigger (0..1023) -> 0..255 matching C2B5 controllerTriggerToByte.
uint8_t encodeTriggerToC2B5Byte(uint16_t trigger_10bit);

// Packs 0x100 data[5] linkFlags: bit0=connected, bit1=failsafe, bits[7:2]=(lq_pct/2)&0x3F.
uint8_t encodeC2B5LinkFlags(bool connected, bool failsafe, uint8_t rf_lq_pct);

// Builds 2-byte 0x010 kCanIdBoardAnnounce ([0x04, 0x01] = [BoardId::R2MoteRx, BoardStatus::Ok]).
Can20AFrame buildC2B5BoardAnnounceFrame(uint8_t board_id = C2B5Can::kBoardIdR2MoteRx,
                                        uint8_t status = C2B5Wire::kBoardStatusOk);

// Returns true iff an incoming 0x011 kCanIdBoardCheck frame requests R2MoteRx presence
// (empty broadcast dlc == 0, or targeted dlc >= 1 && data[0] == 4, non-RTR).
bool shouldReplyToBoardCheckFrame(const Can20AFrame& frame,
                                  uint8_t self_board_id = C2B5Can::kBoardIdR2MoteRx);

// Builds 6-byte 0x100 kCanIdControllerState frame (converting R2Btn masks via mapR2BtnMaskToC2B5CanMask).
Can20AFrame buildC2B5ControllerStateFrame(uint16_t r2_buttons,
                                          uint16_t r2_clicked_buttons,
                                          uint8_t pad_battery_pct,
                                          bool connected,
                                          bool failsafe,
                                          uint8_t rf_lq_pct);

// Builds 6-byte 0x101 kCanIdControllerAnalog frame ([lx, ly, rx, ry, lt, rt]).
Can20AFrame buildC2B5ControllerAnalogFrame(int16_t lx,
                                           int16_t ly,
                                           int16_t rx,
                                           int16_t ry,
                                           uint16_t lt,
                                           uint16_t rt);

// ---------------------------------------------------------------------------
// 2. R2Mote RX Control Phase, <250 ms Failsafe, 200 ms Anti-Lurch, & CAN Snooper
// ---------------------------------------------------------------------------

enum class RxControlPhase : uint8_t {
    AwaitingInitialLink = 0,  // Boot state before first valid armed CRSF 0x16 frame
    Failsafe            = 1,  // Hop-1 disarmed or Hop-2 RF timeout (<250 ms) after link
    AntiLurchHold       = 2,  // Link active; holding 0x101 neutral until 200 ms continuous neutral
    ActiveDriving       = 3,  // Full proportional 0x100 + 0x101 forwarding active
};

class RxCanBridgeEngine {
public:
    using CanTransmitCallback = bool (*)(const Can20AFrame& frame, void* user_ctx);

    void init(const R2MoteConfig& cfg, uint32_t now_ms);
    void applyConfig(const R2MoteConfig& updated_cfg, uint32_t now_ms);

    // Queues a fresh 0x010 BoardAnnounce (e.g. after TWAI bus-off recovery restarts).
    void requestBoardAnnounce() { announce_pending_ = true; }

    // Updates RX GPIO34 ADC_PWR input voltage (11:1 divider -> 0x5203 [31:16] rxVin_mV).
    void setRxVinMillivolts(uint16_t rx_vin_mv, uint32_t now_ms);

    // Processes a single incoming CAN 2.0A frame from C2B5:
    //   - 0x011 (BoardCheck): queues immediate 0x010 [0x04, 0x01] reply if broadcast or id==4
    //   - 0x010 (BoardAnnounce): tracks online CAN nodes (5,000 ms timeout)
    //   - 0x300 (BatteryState): snoops Left/Right/Dome battery level, optional %, optional mV (5s timeout)
    //   - 0x310 (DroidTelemetry): snoops onlineBoardsMask, statusFlags, FX, & rumble notify
    //   - 0x311 (SoundTelemetry): snoops isPlaying, soundSeq, soundBank, & soundTrack
    void onCanFrameReceived(const Can20AFrame& frame, uint32_t now_ms);

    // Deterministic real-time bridge step:
    //   1. Evaluates <250 ms (cfg.fs_timeout_ms) Hop-2 failsafe & 200 ms neutral anti-lurch hold
    //   2. Expires stale CAN node & 0x300 battery entries (> 5,000 ms) and refreshes flight_mode_label
    //   3. Emits pending 0x010 BoardAnnounce and continuous 50/100 Hz + rising-edge 0x100 & 0x101 frames
    void tick(uint32_t now_ms,
              const CrsfRxControlSnapshot& crsf_snap,
              CanTransmitCallback tx_cb,
              void* user_ctx = nullptr);

    RxControlPhase phase() const { return phase_; }
    bool failsafeActive() const {
        return phase_ == RxControlPhase::AwaitingInitialLink ||
               phase_ == RxControlPhase::Failsafe;
    }
    bool connectedFlag() const { return !failsafeActive(); }
    bool antiLurchHoldActive() const { return phase_ == RxControlPhase::AntiLurchHold; }
    bool motionUnlocked() const { return phase_ == RxControlPhase::ActiveDriving; }
    bool everLinked() const { return ever_linked_; }

    // Recommended GPIO2 status LED pattern for R2Mote RX (ADR 0004 & Issue #16):
    //   - DisarmedSearching before initial link
    //   - FailsafeFastBlink whenever in failsafe after initial link (or while RF linked in failsafe)
    //   - LinkedArmed when RF link & armed control are healthy
    LedPattern recommendedLedPattern(bool rf_linked) const;

    // Consumes and returns true if DroidTelemetryState changed since the last consumeTelemetryDirty().
    bool consumeTelemetryDirty();
    const DroidTelemetryState& telemetry() const { return telemetry_; }

    uint32_t stateFramesEmitted() const { return state_frames_emitted_; }
    uint32_t announceFramesEmitted() const { return announce_frames_emitted_; }

private:
    bool isInputWithinNeutralDeadzone(const GamepadState& gp) const;
    void evaluateControlState(uint32_t now_ms, const CrsfRxControlSnapshot& snap);
    void recomputeDerivedTelemetry(uint32_t now_ms);

    R2MoteConfig cfg_{};
    RxControlPhase phase_ = RxControlPhase::AwaitingInitialLink;
    bool ever_linked_ = false;

    // 200 ms continuous neutral-stick + trigger anti-lurch timer
    bool neutral_timer_running_ = false;
    uint32_t neutral_since_ms_ = 0;

    // Button-edge & periodic 50/100 Hz CAN TX scheduler
    bool announce_pending_ = true;
    bool ever_sent_controller_ = false;
    bool last_sent_connected_ = false;
    bool last_sent_failsafe_ = true;
    uint32_t last_controller_tx_ms_ = 0;
    uint16_t prev_active_buttons_ = 0;
    bool seed_buttons_on_entry_ = true;
    uint16_t pending_r2_clicks_ = 0;

    uint32_t state_frames_emitted_ = 0;
    uint32_t announce_frames_emitted_ = 0;

    // Snooped CAN node & telemetry state
    bool node_seen_[16] = {};
    uint32_t node_last_ms_[16] = {};
    uint16_t expected_boards_mask_ = (1u << C2B5Can::kBoardIdR2MoteRx);

    bool kernel_310_seen_ = false;
    bool kernel_310_active_ = false;
    uint32_t kernel_310_last_ms_ = 0;
    uint8_t kernel_310_boards_mask_ = 0;
    uint8_t kernel_310_raw_flags_ = 0;

    uint32_t bat_last_ms_[3] = {};

    DroidTelemetryState telemetry_{};
    DroidTelemetryState last_notified_telemetry_{};
    bool telemetry_dirty_ = true;
};

}  // namespace r2mote
