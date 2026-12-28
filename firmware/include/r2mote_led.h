#pragma once

#include <cstdint>

// GPIO2 Status LED Pattern Engine (ADR 0007 & Issue #13)

namespace r2mote {

enum class LedPattern : uint8_t {
    Booting                     = 0,  // Solid ON during initial boot & self-test
    DisarmedSearching           = 1,  // Slow 1 Hz beacon (150 ms ON / 850 ms OFF)
    LinkedArmed                 = 2,  // Solid ON while active & armed
    FailsafeFastBlink           = 3,  // Urgent 5 Hz blink (100 ms ON / 100 ms OFF)
    PairingDoubleBlink          = 4,  // Double-blink (100 ON, 100 OFF, 100 ON, 700 OFF)
    MaintenanceBreathingOrPulse = 5,  // Triple-pulse maintenance beacon (2000 ms period)
};

class StatusLedEngine {
public:
    void setPattern(LedPattern pattern, uint32_t now_ms = 0);
    LedPattern pattern() const { return pattern_; }

    // Pure deterministic evaluation returning true when active-high GPIO2 LED should be ON.
    bool evaluate(uint32_t now_ms) const;

    static bool evaluatePattern(LedPattern pattern, uint32_t elapsed_ms);

private:
    LedPattern pattern_ = LedPattern::Booting;
    uint32_t pattern_epoch_ms_ = 0;
};

}  // namespace r2mote
