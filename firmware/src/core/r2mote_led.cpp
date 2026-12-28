#include "r2mote_led.h"

namespace r2mote {

void StatusLedEngine::setPattern(LedPattern pattern, uint32_t now_ms) {
    if (pattern_ != pattern) {
        pattern_ = pattern;
        pattern_epoch_ms_ = now_ms;
    }
}

bool StatusLedEngine::evaluate(uint32_t now_ms) const {
    return evaluatePattern(pattern_, static_cast<uint32_t>(now_ms - pattern_epoch_ms_));
}

bool StatusLedEngine::evaluatePattern(LedPattern pattern, uint32_t elapsed_ms) {
    switch (pattern) {
        case LedPattern::Booting:
            return true;

        case LedPattern::DisarmedSearching: {
            // 1 Hz slow beacon: 150 ms ON, 850 ms OFF
            const uint32_t phase = elapsed_ms % 1000u;
            return phase < 150u;
        }

        case LedPattern::LinkedArmed:
            // Solid ON while connected and armed
            return true;

        case LedPattern::FailsafeFastBlink: {
            // 5 Hz rapid alert: 100 ms ON, 100 ms OFF
            const uint32_t phase = elapsed_ms % 200u;
            return phase < 100u;
        }

        case LedPattern::PairingDoubleBlink: {
            // Double-blink every 1,000 ms: [0..100) ON, [200..300) ON
            const uint32_t phase = elapsed_ms % 1000u;
            return (phase < 100u) || (phase >= 200u && phase < 300u);
        }

        case LedPattern::MaintenanceBreathingOrPulse: {
            // Distinct triple heartbeat pulse every 2,000 ms:
            // [0..120) ON, [240..360) ON, [480..600) ON, [600..2000) OFF
            const uint32_t phase = elapsed_ms % 2000u;
            return (phase < 120u) ||
                   (phase >= 240u && phase < 360u) ||
                   (phase >= 480u && phase < 600u);
        }
    }
    return false;
}

}  // namespace r2mote
