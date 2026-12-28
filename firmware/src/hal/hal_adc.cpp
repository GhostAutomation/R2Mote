#include "hal/hal_adc.h"

#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_log.h"
#include "pins_common.h"
#include "r2mote_adc_math.h"
#include "r2mote_types.h"

namespace r2mote::hal {

namespace {

constexpr const char* kTag = "r2mote_adc";
// GPIO34 on Classic ESP32 is permanently mapped to ADC1_CHANNEL_6
static_assert(PIN_ADC_PWR == 34, "PIN_ADC_PWR must be GPIO34 (ADC1_CH6)");
constexpr adc_channel_t kAdcPwrChannel = ADC_CHANNEL_6;

#ifdef ADC_ATTEN_DB_12
constexpr adc_atten_t kAdcPwrAtten = ADC_ATTEN_DB_12;
#else
constexpr adc_atten_t kAdcPwrAtten = ADC_ATTEN_DB_11;
#endif

adc_oneshot_unit_handle_t s_adc_handle = nullptr;
adc_cali_handle_t s_cali_handle = nullptr;
bool s_cali_enabled = false;
bool s_initialized = false;

}  // namespace

bool initAdcPwr() {
    if (s_initialized) {
        return true;
    }

    adc_oneshot_unit_init_cfg_t unit_cfg = {};
    unit_cfg.unit_id = ADC_UNIT_1;
    unit_cfg.ulp_mode = ADC_ULP_MODE_DISABLE;

    esp_err_t err = adc_oneshot_new_unit(&unit_cfg, &s_adc_handle);
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "adc_oneshot_new_unit failed: %s", esp_err_to_name(err));
        return false;
    }

    adc_oneshot_chan_cfg_t chan_cfg = {};
    chan_cfg.bitwidth = ADC_BITWIDTH_DEFAULT;
    chan_cfg.atten = kAdcPwrAtten;

    err = adc_oneshot_config_channel(s_adc_handle, kAdcPwrChannel, &chan_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "adc_oneshot_config_channel failed: %s", esp_err_to_name(err));
        return false;
    }

#if ADC_CALI_SCHEME_LINE_FITTING_SUPPORTED
    adc_cali_line_fitting_config_t cali_cfg = {};
    cali_cfg.unit_id = ADC_UNIT_1;
    cali_cfg.atten = kAdcPwrAtten;
    cali_cfg.bitwidth = ADC_BITWIDTH_DEFAULT;
    if (adc_cali_create_scheme_line_fitting(&cali_cfg, &s_cali_handle) == ESP_OK) {
        s_cali_enabled = true;
    }
#endif

    s_initialized = true;

    AdcRailTelemetry initial{};
    return sampleAdcPwr(&initial);
}

bool sampleAdcPwr(AdcRailTelemetry* out) {
    if (!s_initialized || s_adc_handle == nullptr || out == nullptr) {
        return false;
    }

    constexpr int kNumSamples = 8;
    int32_t raw_sum = 0;
    int valid_samples = 0;
    for (int i = 0; i < kNumSamples; ++i) {
        int raw = 0;
        if (adc_oneshot_read(s_adc_handle, kAdcPwrChannel, &raw) == ESP_OK) {
            raw_sum += raw;
            ++valid_samples;
        }
    }
    if (valid_samples == 0) {
        return false;
    }

    const int raw_avg = static_cast<int>(raw_sum / valid_samples);
    int pin_mv_int = 0;
    if (s_cali_enabled && s_cali_handle != nullptr &&
        adc_cali_raw_to_voltage(s_cali_handle, raw_avg, &pin_mv_int) == ESP_OK) {
        if (pin_mv_int < 0) pin_mv_int = 0;
    } else {
        // Fallback linear conversion across 12-bit 0..3300 mV range
        pin_mv_int = (raw_avg > 0) ? ((raw_avg * 3300) / 4095) : 0;
    }

    const uint32_t pin_mv = static_cast<uint32_t>(pin_mv_int);
    out->pin_mv = static_cast<uint16_t>(pin_mv);

#if defined(R2MOTE_ROLE_RX)
    out->rail_mv = scaleRxVinMv(pin_mv);
    out->lite_battery_pct = 0;
#else
    const LiteBatteryReading lb = computeLiteBattery(pin_mv);
    out->rail_mv = lb.vbat_mv;
    out->lite_battery_pct = lb.battery_pct;
#endif
    return true;
}

}  // namespace r2mote::hal
