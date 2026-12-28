#pragma once

#include <cstddef>
#include <cstdint>

#include "r2mote_nvs.h"
#include "r2mote_types.h"

// Per-Category Configurable Controller Rumble Engine (CPU1 <= 10 Hz — Issue #15)
// Authoritative References: ADR 0002, ADR 0005, ADR 0006
//
// Strictly gated by BOTH:
//   1. Compile-time -DR2MOTE_ENABLE_RUMBLE (0 compiles to complete silence)
//   2. Runtime cfg.isCategoryRumbleEnabled(cat) (rumble_en master + per-category NVS toggles)
//
// Strict Non-Intrusion Rule:
//   Sound (0x5204: sound_playing, sound_seq, sound_bank, sound_track) and FX (0x5205:
//   active_effect_id, fx_seq) updates NEVER trigger vibration under any circumstances!

namespace r2mote {

struct RumbleMotorCommand {
    uint8_t weak_mag = 0;
    uint8_t strong_mag = 0;
    uint16_t duration_ms = 0;
};

struct RumbleInputSnapshot {
    bool gamepad_connected = false;
    uint8_t gamepad_battery_pct = 255;   // 0..100%, 255 = unknown (ignored)
    uint16_t lite_power_rail_mv = 0;     // < 1000 mV = USB-only / unmeasured (ignored)
    uint8_t lite_battery_pct = 0;        // 0..100%
    bool rf_linked = false;
    bool telemetry_valid = false;        // true once at least one telemetry frame arrived
    DroidTelemetryState telemetry{};
};

class RumbleEngine {
public:
    static constexpr uint8_t kWeakMag               = 180u;
    static constexpr uint8_t kStrongMag             = 230u;
    static constexpr uint32_t kMinCmdIntervalMs     = 100u;   // <= 10 Hz strict motor command cap
    static constexpr uint32_t kFailsafeRepeatMs     = 5000u;  // Repeat RF failsafe every 5,000 ms
    static constexpr uint8_t kLowBatWarn1Pct        = 24u;    // < 25% (<= 24%)
    static constexpr uint8_t kLowBatWarn2Pct        = 19u;    // < 20% (<= 19%)
    static constexpr uint8_t kLowBatResetPct        = 30u;    // > 30% hysteresis reset
    static constexpr uint16_t kMinValidLiteRailMv   = 1000u;  // Ignore 0% on USB-only power (< 1000 mV)

    using OutputCallback = bool (*)(uint8_t weak_mag, uint8_t strong_mag, uint16_t duration_ms, void* user_ctx);

    void reset();

    // Evaluates all 5 categories, advances active multi-pulse sequence playback, enforces
    // <= 10 Hz (>= 100 ms) minimum motor command interval, and invokes output_cb (if non-null)
    // and/or populates *out_cmd when a motor command fires on this tick.
    bool tick(uint32_t now_ms,
              const R2MoteConfig& cfg,
              const RumbleInputSnapshot& input,
              OutputCallback output_cb = nullptr,
              void* user_ctx = nullptr,
              RumbleMotorCommand* out_cmd = nullptr);

    bool isPlaying() const { return active_step_idx_ < active_step_count_; }
    uint32_t commandsDispatched() const { return commands_dispatched_; }

private:
    struct PulseStep {
        uint8_t weak_mag = 0;
        uint8_t strong_mag = 0;
        uint16_t duration_ms = 0;
        uint16_t period_ms = 0;  // ON + OFF duration before next step
    };

    struct QueuedSequence {
        uint8_t priority = 0;
        uint8_t step_count = 0;
        PulseStep steps[3] = {};
    };

    struct BatteryThresholdTracker {
        uint8_t stage = 0;  // 0 = normal, 1 = warned <25%, 2 = warned <20%

        bool update(uint8_t pct);
        void reset() { stage = 0; }
    };

    void enqueueSequence(const QueuedSequence& seq);
    static QueuedSequence makeLinkReadySeq();
    static QueuedSequence makeRfFailsafeSeq();
    static QueuedSequence makeDroidAlarmSeq(bool critical);
    static QueuedSequence makeOperatorLowBatSeq();
    static QueuedSequence makeDroidNotifySeq(RumbleNotifyPattern pattern);
    static uint8_t computeDroidAlarmSeverity(const DroidTelemetryState& t);

    // Edge/state trackers
    bool prev_link_ready_ = false;
    bool prev_rf_linked_ = false;
    bool rf_failsafe_latched_ = false;
    uint32_t last_failsafe_fire_ms_ = 0;

    uint8_t prev_droid_severity_ = 0;
    bool telemetry_synced_ = false;
    uint8_t last_rumble_seq_ = 0;

    BatteryThresholdTracker pad_bat_tracker_{};
    BatteryThresholdTracker lite_bat_tracker_{};

    // Active sequence playback & fixed 4-slot pending queue (zero heap)
    PulseStep active_steps_[3] = {};
    uint8_t active_step_count_ = 0;
    uint8_t active_step_idx_ = 0;
    uint8_t active_priority_ = 0;
    bool active_step_dispatched_ = false;
    uint32_t active_step_start_ms_ = 0;

    static constexpr size_t kQueueCap = 4u;
    QueuedSequence pending_queue_[kQueueCap] = {};
    size_t pending_count_ = 0;

    // <= 10 Hz (>= 100 ms) motor command rate-limiter
    bool has_dispatched_ = false;
    uint32_t last_dispatch_ms_ = 0;
    uint32_t commands_dispatched_ = 0;
};

}  // namespace r2mote
