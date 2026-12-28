#include "hal/hal_nvs.h"

#include <algorithm>
#include <cstring>

#include "esp_err.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"
#include "nvs_flash.h"

namespace r2mote::hal {

namespace {

constexpr const char* kTag = "r2mote_nvs";
SemaphoreHandle_t s_cfg_mutex = nullptr;
R2MoteConfig s_active_cfg{};

void ensureMutex() {
    if (s_cfg_mutex == nullptr) {
        static StaticSemaphore_t s_mutex_buf;
        s_cfg_mutex = xSemaphoreCreateMutexStatic(&s_mutex_buf);
    }
}

void readU8OrKeep(nvs_handle_t h, const char* key, uint8_t* dst) {
    uint8_t val = 0;
    if (nvs_get_u8(h, key, &val) == ESP_OK) {
        *dst = val;
    }
}

void readU16OrKeep(nvs_handle_t h, const char* key, uint16_t* dst) {
    uint16_t val = 0;
    if (nvs_get_u16(h, key, &val) == ESP_OK) {
        *dst = val;
    }
}

void readStrOrKeep(nvs_handle_t h, const char* key, char* dst, size_t dst_cap) {
    if (dst == nullptr || dst_cap == 0u) {
        return;
    }
    size_t len = dst_cap;
    char tmp[68] = {};
    if (len > sizeof(tmp)) {
        len = sizeof(tmp);
    }
    if (nvs_get_str(h, key, tmp, &len) == ESP_OK) {
        tmp[sizeof(tmp) - 1u] = '\0';
        const size_t copy_n = std::min(std::strlen(tmp), dst_cap - 1u);
        std::memcpy(dst, tmp, copy_n);
        dst[copy_n] = '\0';
    }
}

bool writeAllKeys(nvs_handle_t h, const R2MoteConfig& cfg) {
    esp_err_t err = ESP_OK;
    auto check = [&](esp_err_t e) {
        if (err == ESP_OK && e != ESP_OK) {
            err = e;
        }
    };

    check(nvs_set_u16(h, NvsKeys::kSchemaVer, cfg.schema_ver));
    check(nvs_set_u8(h, NvsKeys::kDispType, cfg.disp_type));
    check(nvs_set_u8(h, NvsKeys::kDispRot, cfg.disp_rot));
    check(nvs_set_u8(h, NvsKeys::kDispBright, cfg.disp_bright));
    check(nvs_set_u16(h, NvsKeys::kDispSleepS, cfg.disp_sleep_s));
    check(nvs_set_u8(h, NvsKeys::kOsdCycleS, cfg.osd_cycle_s));
    check(nvs_set_u8(h, NvsKeys::kTelemRatio, cfg.telem_ratio));
    check(nvs_set_u16(h, NvsKeys::kTxPwrMw, cfg.tx_pwr_mw));
    check(nvs_set_u8(h, NvsKeys::kDeadzonePct, cfg.deadzone_pct));
    check(nvs_set_u8(h, NvsKeys::kAxisInvMask, cfg.axis_inv_mask));
    check(nvs_set_u8(h, NvsKeys::kLockEnabled, cfg.lock_enabled));
    check(nvs_set_blob(h, NvsKeys::kPairedMac, cfg.paired_mac, kPairedMacLen));
    check(nvs_set_u8(h, NvsKeys::kRumbleEn, cfg.rumble_en));
    check(nvs_set_u8(h, NvsKeys::kRmbReady, cfg.rmb_ready));
    check(nvs_set_u8(h, NvsKeys::kRmbFailsafe, cfg.rmb_failsafe));
    check(nvs_set_u8(h, NvsKeys::kRmbDroidAlm, cfg.rmb_droid_alm));
    check(nvs_set_u8(h, NvsKeys::kRmbOpBat, cfg.rmb_op_bat));
    check(nvs_set_u8(h, NvsKeys::kRmbNotify, cfg.rmb_notify));
    check(nvs_set_u16(h, NvsKeys::kCanKbps, cfg.can_kbps));
    check(nvs_set_u8(h, NvsKeys::kCanRateHz, cfg.can_rate_hz));
    check(nvs_set_u16(h, NvsKeys::kFsTimeoutMs, cfg.fs_timeout_ms));
    check(nvs_set_u8(h, NvsKeys::kSerialMode, cfg.serial_mode));
    check(nvs_set_u8(h, NvsKeys::kPwmEnMask, cfg.pwm_en_mask));
    check(nvs_set_u8(h, NvsKeys::kWifiMode, cfg.wifi_mode));
    check(nvs_set_str(h, NvsKeys::kWifiSsid, cfg.wifi_ssid));
    check(nvs_set_str(h, NvsKeys::kWifiPass, cfg.wifi_pass));

    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "Failed writing NVS keys: %s", esp_err_to_name(err));
        return false;
    }
    return true;
}

}  // namespace

bool initAndLoadNvsConfig(R2MoteConfig* out_cfg) {
    ensureMutex();

    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(kTag, "NVS partition needs format (%s), erasing and re-initializing",
                 esp_err_to_name(err));
        ESP_ERROR_CHECK_WITHOUT_ABORT(nvs_flash_erase());
        err = nvs_flash_init();
    }
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "nvs_flash_init failed: %s", esp_err_to_name(err));
        return false;
    }

    R2MoteConfig cfg = R2MoteConfig::defaultsForRole(activeCompiledRole());

    nvs_handle_t h = 0;
    err = nvs_open(kNvsNamespace, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "nvs_open('%s') failed: %s", kNvsNamespace, esp_err_to_name(err));
        return false;
    }

    uint16_t stored_ver = 0;
    const esp_err_t ver_err = nvs_get_u16(h, NvsKeys::kSchemaVer, &stored_ver);
    if (ver_err == ESP_OK && stored_ver == kNvsSchemaVersion) {
        cfg.schema_ver = stored_ver;
        readU8OrKeep(h, NvsKeys::kDispType, &cfg.disp_type);
        readU8OrKeep(h, NvsKeys::kDispRot, &cfg.disp_rot);
        readU8OrKeep(h, NvsKeys::kDispBright, &cfg.disp_bright);
        readU16OrKeep(h, NvsKeys::kDispSleepS, &cfg.disp_sleep_s);
        readU8OrKeep(h, NvsKeys::kOsdCycleS, &cfg.osd_cycle_s);
        readU8OrKeep(h, NvsKeys::kTelemRatio, &cfg.telem_ratio);
        readU16OrKeep(h, NvsKeys::kTxPwrMw, &cfg.tx_pwr_mw);
        readU8OrKeep(h, NvsKeys::kDeadzonePct, &cfg.deadzone_pct);
        readU8OrKeep(h, NvsKeys::kAxisInvMask, &cfg.axis_inv_mask);
        readU8OrKeep(h, NvsKeys::kLockEnabled, &cfg.lock_enabled);

        size_t mac_len = kPairedMacLen;
        uint8_t mac_tmp[kPairedMacLen] = {};
        if (nvs_get_blob(h, NvsKeys::kPairedMac, mac_tmp, &mac_len) == ESP_OK &&
            mac_len == kPairedMacLen) {
            std::memcpy(cfg.paired_mac, mac_tmp, kPairedMacLen);
        }

        readU8OrKeep(h, NvsKeys::kRumbleEn, &cfg.rumble_en);
        readU8OrKeep(h, NvsKeys::kRmbReady, &cfg.rmb_ready);
        readU8OrKeep(h, NvsKeys::kRmbFailsafe, &cfg.rmb_failsafe);
        readU8OrKeep(h, NvsKeys::kRmbDroidAlm, &cfg.rmb_droid_alm);
        readU8OrKeep(h, NvsKeys::kRmbOpBat, &cfg.rmb_op_bat);
        readU8OrKeep(h, NvsKeys::kRmbNotify, &cfg.rmb_notify);
        readU16OrKeep(h, NvsKeys::kCanKbps, &cfg.can_kbps);
        readU8OrKeep(h, NvsKeys::kCanRateHz, &cfg.can_rate_hz);
        readU16OrKeep(h, NvsKeys::kFsTimeoutMs, &cfg.fs_timeout_ms);
        readU8OrKeep(h, NvsKeys::kSerialMode, &cfg.serial_mode);
        readU8OrKeep(h, NvsKeys::kPwmEnMask, &cfg.pwm_en_mask);
        readU8OrKeep(h, NvsKeys::kWifiMode, &cfg.wifi_mode);
        readStrOrKeep(h, NvsKeys::kWifiSsid, cfg.wifi_ssid, sizeof(cfg.wifi_ssid));
        readStrOrKeep(h, NvsKeys::kWifiPass, cfg.wifi_pass, sizeof(cfg.wifi_pass));

        const ConfigValidationResult vr = validateConfig(cfg);
        if (!vr.ok) {
            ESP_LOGW(kTag, "Invalid NVS key '%s' (%s); resetting invalid config to role defaults",
                     vr.failed_field ? vr.failed_field : "?", vr.detail ? vr.detail : "");
            const uint8_t saved_mac[kPairedMacLen] = {
                cfg.paired_mac[0], cfg.paired_mac[1], cfg.paired_mac[2],
                cfg.paired_mac[3], cfg.paired_mac[4], cfg.paired_mac[5]
            };
            cfg = R2MoteConfig::defaultsForRole(activeCompiledRole());
            std::memcpy(cfg.paired_mac, saved_mac, kPairedMacLen);
            writeAllKeys(h, cfg);
        }
    } else {
        ESP_LOGI(kTag, "Initializing fresh '%s' NVS schema v%u defaults",
                 kNvsNamespace, static_cast<unsigned>(kNvsSchemaVersion));
        if (!writeAllKeys(h, cfg)) {
            nvs_close(h);
            return false;
        }
    }

    nvs_close(h);

    xSemaphoreTake(s_cfg_mutex, portMAX_DELAY);
    s_active_cfg = cfg;
    xSemaphoreGive(s_cfg_mutex);

    if (out_cfg != nullptr) {
        *out_cfg = cfg;
    }
    return true;
}

bool saveNvsConfig(const R2MoteConfig& cfg) {
    const ConfigValidationResult vr = validateConfig(cfg);
    if (!vr.ok) {
        return false;
    }

    nvs_handle_t h = 0;
    const esp_err_t err = nvs_open(kNvsNamespace, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "nvs_open failed during save: %s", esp_err_to_name(err));
        return false;
    }
    const bool ok = writeAllKeys(h, cfg);
    nvs_close(h);
    return ok;
}

R2MoteConfig getActiveConfig() {
    ensureMutex();
    xSemaphoreTake(s_cfg_mutex, portMAX_DELAY);
    const R2MoteConfig copy = s_active_cfg;
    xSemaphoreGive(s_cfg_mutex);
    return copy;
}

bool updateActiveConfigAndPersist(const R2MoteConfig& cfg) {
    ensureMutex();
    xSemaphoreTake(s_cfg_mutex, portMAX_DELAY);
    const bool ok = saveNvsConfig(cfg);
    if (ok) {
        s_active_cfg = cfg;
    }
    xSemaphoreGive(s_cfg_mutex);
    return ok;
}

}  // namespace r2mote::hal
