#include "r2mote_nvs.h"

#include <cstdio>
#include <cstring>

namespace r2mote {

namespace {

int hexNibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

}  // namespace

R2MoteConfig R2MoteConfig::defaultsForRole(BoardRole role) {
    R2MoteConfig cfg{};
    cfg.schema_ver = kNvsSchemaVersion;
    cfg.disp_type = 0;
    cfg.disp_rot = 0;
    cfg.disp_bright = 200;
    cfg.disp_sleep_s = 120;
    cfg.osd_cycle_s = (role == BoardRole::Rx) ? 0 : 30;

    cfg.telem_ratio = 8;
    cfg.tx_pwr_mw = 100;

    cfg.deadzone_pct = 5;
    cfg.axis_inv_mask = 0;
    cfg.lock_enabled = 1;
    std::memset(cfg.paired_mac, 0, sizeof(cfg.paired_mac));
    cfg.rumble_en = 1;
    cfg.rmb_ready = 1;
    cfg.rmb_failsafe = 1;
    cfg.rmb_droid_alm = 1;
    cfg.rmb_op_bat = 1;
    cfg.rmb_notify = 1;

    cfg.can_kbps = 125;
    cfg.can_rate_hz = 50;
    cfg.fs_timeout_ms = 250;
    cfg.serial_mode = 0;
    cfg.pwm_en_mask = 0;

    cfg.wifi_mode = 0;
    cfg.wifi_ssid[0] = '\0';
    std::snprintf(cfg.wifi_pass, sizeof(cfg.wifi_pass), "%s", "r2builders");
    return cfg;
}

bool R2MoteConfig::isCategoryRumbleEnabled(RumbleCategory cat) const {
#if defined(R2MOTE_ENABLE_RUMBLE) && (R2MOTE_ENABLE_RUMBLE == 0)
    (void)cat;
    return false;
#else
    if (rumble_en == 0) {
        return false;
    }
    switch (cat) {
        case RumbleCategory::LinkReady:
            return rmb_ready != 0;
        case RumbleCategory::RfFailsafe:
            return rmb_failsafe != 0;
        case RumbleCategory::DroidAlarm:
            return rmb_droid_alm != 0;
        case RumbleCategory::OperatorLowBattery:
            return rmb_op_bat != 0;
        case RumbleCategory::DroidNotify:
            return rmb_notify != 0;
    }
    return false;
#endif
}

bool R2MoteConfig::hasPairedMac() const {
    for (size_t i = 0; i < kPairedMacLen; ++i) {
        if (paired_mac[i] != 0) {
            return true;
        }
    }
    return false;
}

ConfigValidationResult validateConfig(const R2MoteConfig& cfg) {
    if (cfg.schema_ver != kNvsSchemaVersion) {
        return {false, NvsKeys::kSchemaVer, "must equal 1"};
    }
    if (cfg.disp_type > 4) {
        return {false, NvsKeys::kDispType, "must be in range 0..4"};
    }
    if (cfg.disp_rot > 3) {
        return {false, NvsKeys::kDispRot, "must be in range 0..3"};
    }
    if (cfg.disp_sleep_s > 3600) {
        return {false, NvsKeys::kDispSleepS, "must be in range 0..3600"};
    }
    if (cfg.telem_ratio != 4 && cfg.telem_ratio != 8) {
        return {false, NvsKeys::kTelemRatio, "must be 4 or 8"};
    }
    if (cfg.tx_pwr_mw != 10 && cfg.tx_pwr_mw != 25 &&
        cfg.tx_pwr_mw != 50 && cfg.tx_pwr_mw != 100) {
        return {false, NvsKeys::kTxPwrMw, "must be 10, 25, 50, or 100"};
    }
    if (cfg.deadzone_pct > 30) {
        return {false, NvsKeys::kDeadzonePct, "must be in range 0..30"};
    }
    if (cfg.axis_inv_mask > 0x0F) {
        return {false, NvsKeys::kAxisInvMask, "must be in range 0..15"};
    }
    if (cfg.lock_enabled > 1) {
        return {false, NvsKeys::kLockEnabled, "must be 0 or 1"};
    }
    if (cfg.rumble_en > 1) {
        return {false, NvsKeys::kRumbleEn, "must be 0 or 1"};
    }
    if (cfg.rmb_ready > 1) {
        return {false, NvsKeys::kRmbReady, "must be 0 or 1"};
    }
    if (cfg.rmb_failsafe > 1) {
        return {false, NvsKeys::kRmbFailsafe, "must be 0 or 1"};
    }
    if (cfg.rmb_droid_alm > 1) {
        return {false, NvsKeys::kRmbDroidAlm, "must be 0 or 1"};
    }
    if (cfg.rmb_op_bat > 1) {
        return {false, NvsKeys::kRmbOpBat, "must be 0 or 1"};
    }
    if (cfg.rmb_notify > 1) {
        return {false, NvsKeys::kRmbNotify, "must be 0 or 1"};
    }
    if (cfg.can_kbps != 125 && cfg.can_kbps != 250 &&
        cfg.can_kbps != 500 && cfg.can_kbps != 1000) {
        return {false, NvsKeys::kCanKbps, "must be 125, 250, 500, or 1000"};
    }
    if (cfg.can_rate_hz != 50 && cfg.can_rate_hz != 100) {
        return {false, NvsKeys::kCanRateHz, "must be 50 or 100"};
    }
    if (cfg.fs_timeout_ms < 150 || cfg.fs_timeout_ms > 1000) {
        return {false, NvsKeys::kFsTimeoutMs, "must be in range 150..1000"};
    }
    if (cfg.serial_mode > 4) {
        return {false, NvsKeys::kSerialMode, "must be in range 0..4"};
    }
    if (cfg.pwm_en_mask > 0x0F) {
        return {false, NvsKeys::kPwmEnMask, "must be in range 0..15"};
    }
    if (cfg.wifi_mode > 1) {
        return {false, NvsKeys::kWifiMode, "must be 0 (SoftAP) or 1 (STA_Fallback)"};
    }

    const size_t ssid_len = std::strlen(cfg.wifi_ssid);
    if (ssid_len > kWifiSsidMaxLen) {
        return {false, NvsKeys::kWifiSsid, "must be <= 32 characters"};
    }

    const size_t pass_len = std::strlen(cfg.wifi_pass);
    if (pass_len < kWifiPassMinLen || pass_len > kWifiPassMaxLen) {
        return {false, NvsKeys::kWifiPass, "WPA2 passphrase must be 8..63 characters"};
    }

    return {true, nullptr, nullptr};
}

void formatMacColonHex(const uint8_t mac[6], char out[18]) {
    std::snprintf(out, 18, "%02X:%02X:%02X:%02X:%02X:%02X",
                  mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

bool parseMacColonHex(const char* str, uint8_t out_mac[6]) {
    if (str == nullptr || out_mac == nullptr) {
        return false;
    }
    const size_t len = std::strlen(str);
    if (len != 17) {
        return false;
    }
    uint8_t tmp[6] = {};
    for (size_t i = 0; i < 6; ++i) {
        const size_t pos = i * 3;
        if (i < 5 && str[pos + 2] != ':' && str[pos + 2] != '-') {
            return false;
        }
        const int hi = hexNibble(str[pos]);
        const int lo = hexNibble(str[pos + 1]);
        if (hi < 0 || lo < 0) {
            return false;
        }
        tmp[i] = static_cast<uint8_t>((hi << 4) | lo);
    }
    std::memcpy(out_mac, tmp, 6);
    return true;
}

}  // namespace r2mote
