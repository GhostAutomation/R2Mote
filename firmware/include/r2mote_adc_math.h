#pragma once

#include <cstdint>

// Portable ADC_PWR (GPIO34 / ADC1_CH6) Rail Scaling & 1S State-of-Charge Math
// Authoritative Reference: ADR 0002, ADR 0004, ADR 0007, & Issue #13
//   - R2Mote Lite: 100 kOhm / 100 kOhm (2:1) divider on 1S Li-Ion / LiPo cell -> vbat_mV + 0..100%
//   - R2Mote RX  : 100 kOhm / 10 kOhm (11:1) divider on 7..30 V VIN_DROID -> rxVin_mV

namespace r2mote {

struct LiteBatteryReading {
    uint16_t vbat_mv = 0;
    uint8_t battery_pct = 0;
};

// Scales calibrated GPIO34 pin millivolts through 100k/100k (2:1) divider
uint16_t scaleLiteBatteryMv(uint32_t adc_pin_mv);

// Estimates 0..100% state-of-charge for 1S 18650 / LiPo cell (returns 0% when < 1000 mV)
uint8_t estimate1sBatteryPct(uint16_t vbat_mv);

LiteBatteryReading computeLiteBattery(uint32_t adc_pin_mv);

// Scales calibrated GPIO34 pin millivolts through 100k/10k (11:1) divider for R2Mote RX VIN_DROID
uint16_t scaleRxVinMv(uint32_t adc_pin_mv);

}  // namespace r2mote
