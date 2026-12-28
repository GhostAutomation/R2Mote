#pragma once

#include <cstdint>

// Physical Tactile Button Debounce & Hold State Machine
// Used for:
//   - BIND / WIFI (GPIO35, shared): <1,000 ms short press = CRSF RX_BIND;
//     5,000 ms continuous hold while disarmed = <300 ms warm reboot into Maintenance Mode;
//     short press in Maintenance Mode (after boot button release) = exit Maintenance Mode.
//   - PAIR (GPIO36, Lite #14): <500 ms short press = Tier 2 OSD page cycle;
//     3,000 ms continuous hold while disarmed = 30 s Convention Lock pairing window.

namespace r2mote {

enum class ButtonEvent : uint8_t {
    None       = 0,
    ShortPress = 1,
    LongHold   = 2,
};

class ButtonHoldFsm {
public:
    static constexpr uint32_t kDefaultDebounceMs      = 30u;
    static constexpr uint32_t kDefaultShortMaxMs      = 1000u;
    static constexpr uint32_t kBindWifiHoldMs         = 5000u;
    static constexpr uint32_t kPairHoldMs             = 3000u;

    explicit ButtonHoldFsm(uint32_t long_hold_ms = kBindWifiHoldMs,
                           uint32_t short_max_ms = kDefaultShortMaxMs,
                           uint32_t debounce_ms = kDefaultDebounceMs);

    // Resets state; if raw_pressed_at_boot is true (e.g. finger still holding GPIO35
    // immediately after <300 ms warm reboot into Maintenance Mode), ignores that press
    // until the button is cleanly released first.
    void reset(uint32_t now_ms, bool raw_pressed_at_boot = false);

    // Updates button state. When is_armed == true, ALL ShortPress and LongHold events
    // are strictly suppressed so driving motion can never accidentally trigger RF bind
    // or Maintenance Mode reboot.
    ButtonEvent update(uint32_t now_ms, bool raw_pressed, bool is_armed);

    bool isPressed() const { return stable_pressed_; }

private:
    uint32_t long_hold_ms_;
    uint32_t short_max_ms_;
    uint32_t debounce_ms_;

    bool raw_last_ = false;
    uint32_t raw_change_ms_ = 0;
    bool stable_pressed_ = false;
    uint32_t press_start_ms_ = 0;
    bool long_fired_ = false;
    bool armed_tainted_ = false;
    bool wait_for_initial_release_ = false;
};

}  // namespace r2mote
