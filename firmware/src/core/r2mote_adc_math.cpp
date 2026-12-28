#include "r2mote_adc_math.h"

namespace r2mote {

uint16_t scaleLiteBatteryMv(uint32_t adc_pin_mv) {
    // R2Mote Lite: 100 kOhm / 100 kOhm (2:1) divider on 1S VBAT
    const uint32_t scaled = adc_pin_mv * 2u;
    return (scaled > 65535u) ? 65535u : static_cast<uint16_t>(scaled);
}

uint8_t estimate1sBatteryPct(uint16_t vbat_mv) {
    // Below 1.0 V means battery switch is OFF / unpopulated while running on USB
    if (vbat_mv < 1000u) {
        return 0u;
    }
    if (vbat_mv <= 3300u) {
        return 0u;
    }
    if (vbat_mv >= 4150u) {
        return 100u;
    }

    // Piecewise-linear 1S Li-Ion / LiPo light-load discharge curve (~200 mA load):
    //   3300 mV ->   0%
    //   3500 mV ->  10%
    //   3600 mV ->  25%
    //   3700 mV ->  50%
    //   3850 mV ->  75%
    //   4050 mV ->  92%
    //   4150 mV -> 100%
    struct CurvePoint {
        uint16_t mv;
        uint8_t pct;
    };
    static constexpr CurvePoint kCurve[] = {
        {3300u, 0u},
        {3500u, 10u},
        {3600u, 25u},
        {3700u, 50u},
        {3850u, 75u},
        {4050u, 92u},
        {4150u, 100u},
    };

    for (unsigned i = 0; i + 1 < (sizeof(kCurve) / sizeof(kCurve[0])); ++i) {
        if (vbat_mv >= kCurve[i].mv && vbat_mv <= kCurve[i + 1].mv) {
            const uint32_t dv = static_cast<uint32_t>(vbat_mv - kCurve[i].mv);
            const uint32_t span_v = static_cast<uint32_t>(kCurve[i + 1].mv - kCurve[i].mv);
            const uint32_t span_p = static_cast<uint32_t>(kCurve[i + 1].pct - kCurve[i].pct);
            return static_cast<uint8_t>(kCurve[i].pct + (dv * span_p + span_v / 2u) / span_v);
        }
    }
    return 100u;
}

LiteBatteryReading computeLiteBattery(uint32_t adc_pin_mv) {
    LiteBatteryReading out{};
    out.vbat_mv = scaleLiteBatteryMv(adc_pin_mv);
    out.battery_pct = estimate1sBatteryPct(out.vbat_mv);
    return out;
}

uint16_t scaleRxVinMv(uint32_t adc_pin_mv) {
    // R2Mote RX: 100 kOhm / 10 kOhm (11:1) divider on 7..30 V VIN_DROID
    const uint32_t scaled = adc_pin_mv * 11u;
    return (scaled > 65535u) ? 65535u : static_cast<uint16_t>(scaled);
}

}  // namespace r2mote
