#include "r2mote_rumble.h"

#include <cstring>

namespace r2mote {

namespace {

constexpr uint8_t kPrioLinkReady   = 1u;
constexpr uint8_t kPrioOperatorBat = 2u;
constexpr uint8_t kPrioDroidNotify = 3u;
constexpr uint8_t kPrioRfFailsafe  = 4u;
constexpr uint8_t kPrioDroidAlarm  = 5u;

}  // namespace

bool RumbleEngine::BatteryThresholdTracker::update(uint8_t pct) {
    if (pct > kLowBatResetPct) {
        stage = 0u;
        return false;
    }
    if (pct <= kLowBatWarn2Pct) {
        if (stage < 2u) {
            stage = 2u;
            return true;
        }
        return false;
    }
    if (pct <= kLowBatWarn1Pct) {
        if (stage < 1u) {
            stage = 1u;
            return true;
        }
        return false;
    }
    return false;
}

void RumbleEngine::reset() {
    prev_link_ready_ = false;
    prev_rf_linked_ = false;
    rf_failsafe_latched_ = false;
    last_failsafe_fire_ms_ = 0;

    prev_droid_severity_ = 0;
    telemetry_synced_ = false;
    last_rumble_seq_ = 0;

    pad_bat_tracker_.reset();
    lite_bat_tracker_.reset();

    active_step_count_ = 0;
    active_step_idx_ = 0;
    active_priority_ = 0;
    active_step_dispatched_ = false;
    active_step_start_ms_ = 0;

    pending_count_ = 0;
    has_dispatched_ = false;
    last_dispatch_ms_ = 0;
    commands_dispatched_ = 0;
}

uint8_t RumbleEngine::computeDroidAlarmSeverity(const DroidTelemetryState& t) {
    const uint8_t alarm_level = static_cast<uint8_t>((t.status_flags >> 3) & 0x03u);
    const bool droid_failsafe = (t.status_flags & 0x02u) != 0u;
    if (alarm_level >= 2u || droid_failsafe) {
        return 2u;  // Critical
    }

    const bool bat_low =
        (t.battery_left.present && (t.battery_left.level & 0x03u) == 0u) ||
        (t.battery_right.present && (t.battery_right.level & 0x03u) == 0u) ||
        (t.battery_dome.present && (t.battery_dome.level & 0x03u) == 0u);
    if (alarm_level == 1u || bat_low) {
        return 1u;  // Warning
    }
    return 0u;
}

RumbleEngine::QueuedSequence RumbleEngine::makeLinkReadySeq() {
    QueuedSequence seq{};
    seq.priority = kPrioLinkReady;
    seq.step_count = 1u;
    seq.steps[0] = {kWeakMag, 0u, 150u, 150u};
    return seq;
}

RumbleEngine::QueuedSequence RumbleEngine::makeRfFailsafeSeq() {
    QueuedSequence seq{};
    seq.priority = kPrioRfFailsafe;
    seq.step_count = 3u;
    // 3 x 120 ms Weak pulses (120 ms ON, 80 ms OFF -> 200 ms period)
    seq.steps[0] = {kWeakMag, 0u, 120u, 200u};
    seq.steps[1] = {kWeakMag, 0u, 120u, 200u};
    seq.steps[2] = {kWeakMag, 0u, 120u, 120u};
    return seq;
}

RumbleEngine::QueuedSequence RumbleEngine::makeDroidAlarmSeq(bool critical) {
    QueuedSequence seq{};
    seq.priority = kPrioDroidAlarm;
    seq.step_count = critical ? 3u : 2u;
    // 2 x 400 ms Strong (Warning) or 3 x 400 ms Strong (Critical), 150 ms OFF gap
    seq.steps[0] = {0u, kStrongMag, 400u, 550u};
    seq.steps[1] = {0u, kStrongMag, 400u, static_cast<uint16_t>(critical ? 550u : 400u)};
    if (critical) {
        seq.steps[2] = {0u, kStrongMag, 400u, 400u};
    }
    return seq;
}

RumbleEngine::QueuedSequence RumbleEngine::makeOperatorLowBatSeq() {
    QueuedSequence seq{};
    seq.priority = kPrioOperatorBat;
    seq.step_count = 2u;
    // Strong 200 ms -> Weak 200 ms left-to-right sweep
    seq.steps[0] = {0u, kStrongMag, 200u, 200u};
    seq.steps[1] = {kWeakMag, 0u, 200u, 200u};
    return seq;
}

RumbleEngine::QueuedSequence RumbleEngine::makeDroidNotifySeq(RumbleNotifyPattern pattern) {
    QueuedSequence seq{};
    seq.priority = kPrioDroidNotify;
    switch (pattern) {
        case RumbleNotifyPattern::ShortTick:
            seq.step_count = 1u;
            seq.steps[0] = {kWeakMag, 0u, 50u, 100u};
            break;
        case RumbleNotifyPattern::DoubleTap:
            // 2 x 80 ms Weak (80 ms ON, 70 ms OFF -> 150 ms period)
            seq.step_count = 2u;
            seq.steps[0] = {kWeakMag, 0u, 80u, 150u};
            seq.steps[1] = {kWeakMag, 0u, 80u, 100u};
            break;
        case RumbleNotifyPattern::Warning:
            seq.step_count = 1u;
            seq.steps[0] = {0u, kStrongMag, 300u, 300u};
            break;
        case RumbleNotifyPattern::Critical:
            // 3 x 400 ms Strong (400 ms ON, 120 ms OFF -> 520 ms period)
            seq.step_count = 3u;
            seq.steps[0] = {0u, kStrongMag, 400u, 520u};
            seq.steps[1] = {0u, kStrongMag, 400u, 520u};
            seq.steps[2] = {0u, kStrongMag, 400u, 400u};
            break;
        case RumbleNotifyPattern::None:
            break;
    }
    return seq;
}

void RumbleEngine::enqueueSequence(const QueuedSequence& seq) {
    if (seq.step_count == 0u) {
        return;
    }
    if (!isPlaying() || seq.priority > active_priority_) {
        std::memcpy(active_steps_, seq.steps, sizeof(active_steps_));
        active_step_count_ = seq.step_count;
        active_step_idx_ = 0u;
        active_priority_ = seq.priority;
        active_step_dispatched_ = false;
        return;
    }

    if (pending_count_ < kQueueCap) {
        pending_queue_[pending_count_++] = seq;
        return;
    }

    // Replace lowest-priority queued item if incoming sequence is higher priority
    size_t min_idx = 0;
    for (size_t i = 1; i < kQueueCap; ++i) {
        if (pending_queue_[i].priority < pending_queue_[min_idx].priority) {
            min_idx = i;
        }
    }
    if (seq.priority > pending_queue_[min_idx].priority) {
        pending_queue_[min_idx] = seq;
    }
}

bool RumbleEngine::tick(uint32_t now_ms,
                        const R2MoteConfig& cfg,
                        const RumbleInputSnapshot& input,
                        OutputCallback output_cb,
                        void* user_ctx,
                        RumbleMotorCommand* out_cmd) {
    if (out_cmd != nullptr) {
        *out_cmd = RumbleMotorCommand{};
    }

#if defined(R2MOTE_ENABLE_RUMBLE) && (R2MOTE_ENABLE_RUMBLE == 0)
    (void)now_ms;
    (void)cfg;
    (void)input;
    (void)output_cb;
    (void)user_ctx;
    active_step_count_ = 0u;
    active_step_idx_ = 0u;
    pending_count_ = 0u;
    return false;
#else
    const bool link_ready = input.gamepad_connected && input.rf_linked;

    // 1. LinkReady (rmb_ready): false -> true transition of (gamepad_connected && rf_linked)
    if (!prev_link_ready_ && link_ready) {
        if (cfg.isCategoryRumbleEnabled(RumbleCategory::LinkReady)) {
            enqueueSequence(makeLinkReadySeq());
        }
    }
    prev_link_ready_ = link_ready;

    // 2. RfFailsafe (rmb_failsafe): rf_linked true -> false while gamepad_connected, repeating every 5,000 ms
    if (!input.gamepad_connected || input.rf_linked) {
        rf_failsafe_latched_ = false;
    } else if (prev_rf_linked_ && !input.rf_linked && input.gamepad_connected) {
        rf_failsafe_latched_ = true;
        last_failsafe_fire_ms_ = now_ms;
        if (cfg.isCategoryRumbleEnabled(RumbleCategory::RfFailsafe)) {
            enqueueSequence(makeRfFailsafeSeq());
        }
    } else if (rf_failsafe_latched_ &&
               static_cast<uint32_t>(now_ms - last_failsafe_fire_ms_) >= kFailsafeRepeatMs) {
        last_failsafe_fire_ms_ = now_ms;
        if (cfg.isCategoryRumbleEnabled(RumbleCategory::RfFailsafe)) {
            enqueueSequence(makeRfFailsafeSeq());
        }
    }
    prev_rf_linked_ = input.rf_linked;

    // 3 & 5. DroidAlarm (rmb_droid_alm) & DroidNotify (rmb_notify)
    //        STRICTLY ignores sound_playing, sound_seq, sound_bank, sound_track, active_effect_id, fx_seq!
    const bool telem_ok = input.telemetry_valid || (input.telemetry.last_update_ms != 0u);
    if (telem_ok) {
        const uint8_t cur_sev = computeDroidAlarmSeverity(input.telemetry);
        if (cur_sev > prev_droid_severity_) {
            if (cfg.isCategoryRumbleEnabled(RumbleCategory::DroidAlarm)) {
                enqueueSequence(makeDroidAlarmSeq(/*critical=*/cur_sev >= 2u));
            }
        }
        prev_droid_severity_ = cur_sev;

        if (!telemetry_synced_) {
            // Initial telemetry sync guard: latch starting rumble_seq without phantom vibration!
            telemetry_synced_ = true;
            last_rumble_seq_ = input.telemetry.rumble_seq;
        } else if (input.telemetry.rumble_seq != last_rumble_seq_) {
            last_rumble_seq_ = input.telemetry.rumble_seq;
            if (input.telemetry.rumble_cmd != RumbleNotifyPattern::None &&
                cfg.isCategoryRumbleEnabled(RumbleCategory::DroidNotify)) {
                enqueueSequence(makeDroidNotifySeq(input.telemetry.rumble_cmd));
            }
        }
    }

    // 4. OperatorLowBattery (rmb_op_bat): gamepad battery_pct (0..100, ignoring 255) &
    //    Lite 1S battery_pct (ignoring 0% when power_rail_mv < 1000 mV on USB-only power)
    bool op_bat_triggered = false;
    if (!input.gamepad_connected) {
        pad_bat_tracker_.reset();
    } else if (input.gamepad_battery_pct <= 100u) {
        if (pad_bat_tracker_.update(input.gamepad_battery_pct)) {
            op_bat_triggered = true;
        }
    }

    if (input.lite_power_rail_mv >= kMinValidLiteRailMv && input.lite_battery_pct <= 100u) {
        if (lite_bat_tracker_.update(input.lite_battery_pct)) {
            op_bat_triggered = true;
        }
    }

    if (op_bat_triggered && cfg.isCategoryRumbleEnabled(RumbleCategory::OperatorLowBattery)) {
        enqueueSequence(makeOperatorLowBatSeq());
    }

    // Abort playback cleanly if gamepad disconnected or master rumble switched off
    if (!input.gamepad_connected || cfg.rumble_en == 0u) {
        active_step_count_ = 0u;
        active_step_idx_ = 0u;
        active_step_dispatched_ = false;
        pending_count_ = 0u;
        return false;
    }

    // Advance completed step to next step or next queued sequence
    if (isPlaying() && active_step_dispatched_) {
        const uint16_t step_period = active_steps_[active_step_idx_].period_ms;
        if (static_cast<uint32_t>(now_ms - active_step_start_ms_) >= step_period) {
            ++active_step_idx_;
            active_step_dispatched_ = false;
        }
    }

    if (!isPlaying() && pending_count_ > 0u) {
        const QueuedSequence next = pending_queue_[0];
        for (size_t i = 1; i < pending_count_; ++i) {
            pending_queue_[i - 1] = pending_queue_[i];
        }
        --pending_count_;
        std::memcpy(active_steps_, next.steps, sizeof(active_steps_));
        active_step_count_ = next.step_count;
        active_step_idx_ = 0u;
        active_priority_ = next.priority;
        active_step_dispatched_ = false;
    }

    // Dispatch pending step if <= 10 Hz (>= 100 ms) motor command gate is satisfied
    if (isPlaying() && !active_step_dispatched_) {
        if (!has_dispatched_ ||
            static_cast<uint32_t>(now_ms - last_dispatch_ms_) >= kMinCmdIntervalMs) {
            const PulseStep& step = active_steps_[active_step_idx_];
            active_step_dispatched_ = true;
            active_step_start_ms_ = now_ms;
            has_dispatched_ = true;
            last_dispatch_ms_ = now_ms;
            ++commands_dispatched_;

            if (out_cmd != nullptr) {
                out_cmd->weak_mag = step.weak_mag;
                out_cmd->strong_mag = step.strong_mag;
                out_cmd->duration_ms = step.duration_ms;
            }
            if (output_cb != nullptr) {
                (void)output_cb(step.weak_mag, step.strong_mag, step.duration_ms, user_ctx);
            }
            return true;
        }
    }

    return false;
#endif
}

}  // namespace r2mote
