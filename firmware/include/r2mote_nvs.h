#pragma once

#include <cstddef>
#include <cstdint>

#include "r2mote_types.h"

// Canonical "r2mote" NVS Schema at Flash Offset 0x9000 (20 KB / 0x5000)
// Authoritative Reference: ADR 0003 & GitHub Issue #13 / #17
// Every NVS key MUST be <= 15 ASCII characters (ESP-IDF NVS_KEY_NAME_MAX_SIZE - 1).

namespace r2mote {

constexpr const char kNvsNamespace[]       = "r2mote";
constexpr uint32_t kNvsPartitionOffset     = 0x9000u;
constexpr uint32_t kNvsPartitionSizeBytes  = 0x5000u;  // 20,480 bytes (5 x 4KB pages)
constexpr uint16_t kNvsSchemaVersion       = 1u;
constexpr size_t kNvsMaxKeyLen             = 15u;
constexpr size_t kWifiSsidMaxLen           = 32u;
constexpr size_t kWifiPassMinLen           = 8u;
constexpr size_t kWifiPassMaxLen           = 63u;
constexpr size_t kPairedMacLen             = 6u;

namespace NvsKeys {
constexpr const char kSchemaVer[]    = "schema_ver";
constexpr const char kDispType[]     = "disp_type";
constexpr const char kDispRot[]      = "disp_rot";
constexpr const char kDispBright[]   = "disp_bright";
constexpr const char kDispSleepS[]   = "disp_sleep_s";
constexpr const char kOsdCycleS[]    = "osd_cycle_s";
constexpr const char kTelemRatio[]   = "telem_ratio";
constexpr const char kTxPwrMw[]      = "tx_pwr_mw";
constexpr const char kDeadzonePct[]  = "deadzone_pct";
constexpr const char kAxisInvMask[]  = "axis_inv_mask";
constexpr const char kLockEnabled[]  = "lock_enabled";
constexpr const char kPairedMac[]    = "paired_mac";
constexpr const char kRumbleEn[]     = "rumble_en";
constexpr const char kRmbReady[]     = "rmb_ready";
constexpr const char kRmbFailsafe[]  = "rmb_failsafe";
constexpr const char kRmbDroidAlm[]  = "rmb_droid_alm";
constexpr const char kRmbOpBat[]     = "rmb_op_bat";
constexpr const char kRmbNotify[]    = "rmb_notify";
constexpr const char kCanKbps[]      = "can_kbps";
constexpr const char kCanRateHz[]    = "can_rate_hz";
constexpr const char kFsTimeoutMs[]  = "fs_timeout_ms";
constexpr const char kSerialMode[]   = "serial_mode";
constexpr const char kPwmEnMask[]    = "pwm_en_mask";
constexpr const char kWifiMode[]     = "wifi_mode";
constexpr const char kWifiSsid[]     = "wifi_ssid";
constexpr const char kWifiPass[]     = "wifi_pass";
}  // namespace NvsKeys

static_assert(sizeof(kNvsNamespace) - 1 <= kNvsMaxKeyLen, "NVS namespace > 15 chars");
static_assert(sizeof(NvsKeys::kSchemaVer) - 1 <= kNvsMaxKeyLen, "key > 15 chars");
static_assert(sizeof(NvsKeys::kDispType) - 1 <= kNvsMaxKeyLen, "key > 15 chars");
static_assert(sizeof(NvsKeys::kDispRot) - 1 <= kNvsMaxKeyLen, "key > 15 chars");
static_assert(sizeof(NvsKeys::kDispBright) - 1 <= kNvsMaxKeyLen, "key > 15 chars");
static_assert(sizeof(NvsKeys::kDispSleepS) - 1 <= kNvsMaxKeyLen, "key > 15 chars");
static_assert(sizeof(NvsKeys::kOsdCycleS) - 1 <= kNvsMaxKeyLen, "key > 15 chars");
static_assert(sizeof(NvsKeys::kTelemRatio) - 1 <= kNvsMaxKeyLen, "key > 15 chars");
static_assert(sizeof(NvsKeys::kTxPwrMw) - 1 <= kNvsMaxKeyLen, "key > 15 chars");
static_assert(sizeof(NvsKeys::kDeadzonePct) - 1 <= kNvsMaxKeyLen, "key > 15 chars");
static_assert(sizeof(NvsKeys::kAxisInvMask) - 1 <= kNvsMaxKeyLen, "key > 15 chars");
static_assert(sizeof(NvsKeys::kLockEnabled) - 1 <= kNvsMaxKeyLen, "key > 15 chars");
static_assert(sizeof(NvsKeys::kPairedMac) - 1 <= kNvsMaxKeyLen, "key > 15 chars");
static_assert(sizeof(NvsKeys::kRumbleEn) - 1 <= kNvsMaxKeyLen, "key > 15 chars");
static_assert(sizeof(NvsKeys::kRmbReady) - 1 <= kNvsMaxKeyLen, "key > 15 chars");
static_assert(sizeof(NvsKeys::kRmbFailsafe) - 1 <= kNvsMaxKeyLen, "key > 15 chars");
static_assert(sizeof(NvsKeys::kRmbDroidAlm) - 1 <= kNvsMaxKeyLen, "key > 15 chars");
static_assert(sizeof(NvsKeys::kRmbOpBat) - 1 <= kNvsMaxKeyLen, "key > 15 chars");
static_assert(sizeof(NvsKeys::kRmbNotify) - 1 <= kNvsMaxKeyLen, "key > 15 chars");
static_assert(sizeof(NvsKeys::kCanKbps) - 1 <= kNvsMaxKeyLen, "key > 15 chars");
static_assert(sizeof(NvsKeys::kCanRateHz) - 1 <= kNvsMaxKeyLen, "key > 15 chars");
static_assert(sizeof(NvsKeys::kFsTimeoutMs) - 1 <= kNvsMaxKeyLen, "key > 15 chars");
static_assert(sizeof(NvsKeys::kSerialMode) - 1 <= kNvsMaxKeyLen, "key > 15 chars");
static_assert(sizeof(NvsKeys::kPwmEnMask) - 1 <= kNvsMaxKeyLen, "key > 15 chars");
static_assert(sizeof(NvsKeys::kWifiMode) - 1 <= kNvsMaxKeyLen, "key > 15 chars");
static_assert(sizeof(NvsKeys::kWifiSsid) - 1 <= kNvsMaxKeyLen, "key > 15 chars");
static_assert(sizeof(NvsKeys::kWifiPass) - 1 <= kNvsMaxKeyLen, "key > 15 chars");

struct R2MoteConfig {
    uint16_t schema_ver = kNvsSchemaVersion;

    // Shared Optional Display (0 B idle RAM when disp_type == 0)
    uint8_t disp_type    = 0;    // 0=None, 1=I2C_128x32, 2=I2C_128x64, 3=SPI_160x80, 4=SPI_240x240
    uint8_t disp_rot     = 0;    // 0..3
    uint8_t disp_bright  = 200;  // 0..255
    uint16_t disp_sleep_s = 120; // 0..3600 (0 = disable sleep)
    uint8_t osd_cycle_s  = 30;   // Default 30 on Lite (auto-return s), 0 on RX (auto-cycle s)

    // Stock ExpressLRS v4 Radio Parameters
    uint8_t telem_ratio = 8;     // 4 (1:4) or 8 (1:8)
    uint16_t tx_pwr_mw  = 100;   // 10, 25, 50, or 100

    // R2Mote Lite Gamepad Input, Convention Lock, & Per-Category Controller Rumble
    uint8_t deadzone_pct  = 5;   // 0..30%
    uint8_t axis_inv_mask = 0;   // bit0=LX, bit1=LY, bit2=RX, bit3=RY (0..15)
    uint8_t lock_enabled  = 1;   // 0..1
    uint8_t paired_mac[kPairedMacLen] = {0, 0, 0, 0, 0, 0};
    uint8_t rumble_en     = 1;   // 0..1 master rumble switch
    uint8_t rmb_ready     = 1;   // 0..1 Link Ready pulse
    uint8_t rmb_failsafe  = 1;   // 0..1 RF Failsafe pulses
    uint8_t rmb_droid_alm = 1;   // 0..1 Droid Battery / CAN Alarm
    uint8_t rmb_op_bat    = 1;   // 0..1 Operator Low Battery sweep
    uint8_t rmb_notify    = 1;   // 0..1 Explicit droid rx.notify() commands

    // R2Mote RX Outputs & End-to-End Failsafe
    uint16_t can_kbps     = 125;  // 125, 250, 500, or 1000
    uint8_t can_rate_hz   = 50;   // 50 or 100
    uint16_t fs_timeout_ms = 250; // 150..1000 ms
    uint8_t serial_mode   = 0;    // 0..4 (RxSerialMode)
    uint8_t pwm_en_mask   = 0;    // 0..15 (CH1..CH4 bitmask)

    // Maintenance Mode Wi-Fi
    uint8_t wifi_mode = 0;        // 0=SoftAP, 1=STA_Fallback
    char wifi_ssid[kWifiSsidMaxLen + 1] = "";
    char wifi_pass[kWifiPassMaxLen + 1] = "r2builders";

    static R2MoteConfig defaultsForRole(BoardRole role);

    bool isCategoryRumbleEnabled(RumbleCategory cat) const;
    bool hasPairedMac() const;
};

struct ConfigValidationResult {
    bool ok = true;
    const char* failed_field = nullptr;
    const char* detail = nullptr;
};

ConfigValidationResult validateConfig(const R2MoteConfig& cfg);

// MAC string helpers ("AA:BB:CC:DD:EE:FF" <-> 6-byte blob)
void formatMacColonHex(const uint8_t mac[6], char out[18]);
bool parseMacColonHex(const char* str, uint8_t out_mac[6]);

}  // namespace r2mote
