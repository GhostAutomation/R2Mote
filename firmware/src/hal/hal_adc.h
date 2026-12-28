#pragma once

#include <cstdint>

namespace r2mote::hal {

struct AdcRailTelemetry {
    uint16_t pin_mv = 0;
    uint16_t rail_mv = 0;          // vbat_mV (2:1) on Lite; rxVin_mV (11:1) on RX
    uint8_t lite_battery_pct = 0;  // 0..100% on Lite; 0 on RX
};

// Configures ADC1_CH6 (GPIO34 = PIN_ADC_PWR) with eFuse line-fitting calibration.
bool initAdcPwr();

// Samples GPIO34 (8x hardware average + calibration) safely alongside active BT or Wi-Fi.
bool sampleAdcPwr(AdcRailTelemetry* out);

}  // namespace r2mote::hal
