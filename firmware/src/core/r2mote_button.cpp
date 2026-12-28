#include "r2mote_button.h"

namespace r2mote {

ButtonHoldFsm::ButtonHoldFsm(uint32_t long_hold_ms,
                             uint32_t short_max_ms,
                             uint32_t debounce_ms)
    : long_hold_ms_(long_hold_ms),
      short_max_ms_(short_max_ms),
      debounce_ms_(debounce_ms) {}

void ButtonHoldFsm::reset(uint32_t now_ms, bool raw_pressed_at_boot) {
    raw_last_ = raw_pressed_at_boot;
    raw_change_ms_ = now_ms;
    stable_pressed_ = raw_pressed_at_boot;
    press_start_ms_ = now_ms;
    long_fired_ = false;
    armed_tainted_ = false;
    wait_for_initial_release_ = raw_pressed_at_boot;
}

ButtonEvent ButtonHoldFsm::update(uint32_t now_ms, bool raw_pressed, bool is_armed) {
    if (raw_pressed != raw_last_) {
        raw_last_ = raw_pressed;
        raw_change_ms_ = now_ms;
    }

    const bool prev_stable = stable_pressed_;
    if (static_cast<uint32_t>(now_ms - raw_change_ms_) >= debounce_ms_) {
        stable_pressed_ = raw_last_;
    }

    // Ignore residual boot hold until button has been cleanly released once
    if (wait_for_initial_release_) {
        if (!stable_pressed_) {
            wait_for_initial_release_ = false;
        }
        return ButtonEvent::None;
    }

    // Rising press edge
    if (stable_pressed_ && !prev_stable) {
        press_start_ms_ = now_ms;
        long_fired_ = false;
        armed_tainted_ = is_armed;
        return ButtonEvent::None;
    }

    // Active hold
    if (stable_pressed_) {
        if (is_armed) {
            armed_tainted_ = true;
        }
        const uint32_t held_ms = static_cast<uint32_t>(now_ms - press_start_ms_);
        if (!long_fired_ && !armed_tainted_ && !is_armed && held_ms >= long_hold_ms_) {
            long_fired_ = true;
            return ButtonEvent::LongHold;
        }
        return ButtonEvent::None;
    }

    // Falling release edge
    if (!stable_pressed_ && prev_stable) {
        const uint32_t held_ms = static_cast<uint32_t>(now_ms - press_start_ms_);
        const bool suppress = long_fired_ || armed_tainted_ || is_armed;
        long_fired_ = false;
        armed_tainted_ = false;
        if (!suppress && held_ms < short_max_ms_) {
            return ButtonEvent::ShortPress;
        }
    }

    return ButtonEvent::None;
}

}  // namespace r2mote
