#include "hal/hal_ota_boot.h"

#include <cstdio>
#include <cstring>

#include "esp_attr.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_timer.h"

namespace r2mote::hal {

namespace {

constexpr const char* kTag = "r2mote_boot";

// Survives esp_restart() warm reboots in RTC Slow Memory without touching Flash/NVS
RTC_NOINIT_ATTR RtcMaintenanceToken s_rtc_maint_token;

struct DeferredRebootArgs {
    bool into_maintenance = false;
    MaintenanceEntryReason reason = MaintenanceEntryReason::None;
};

DeferredRebootArgs s_deferred_args{};
esp_timer_handle_t s_reboot_timer = nullptr;

void deferredRebootTimerCb(void* arg) {
    const auto* params = static_cast<const DeferredRebootArgs*>(arg);
    if (params != nullptr && params->into_maintenance) {
        rebootIntoMaintenanceModeNow(params->reason);
    } else {
        rebootNormalNow();
    }
}

}  // namespace

bool consumeMaintenanceBootToken(MaintenanceEntryReason* out_reason) {
    const esp_reset_reason_t rst = esp_reset_reason();
    const RtcMaintenanceToken snapshot = s_rtc_maint_token;

    // Always wipe the token immediately in RTC RAM so any unexpected crash/panic/brownout
    // during Maintenance Mode reboots safely into normal driving mode.
    clearMaintenanceToken(s_rtc_maint_token);

    if (rst != ESP_RST_SW) {
        return false;
    }
    if (!isValidMaintenanceToken(snapshot)) {
        return false;
    }
    if (out_reason != nullptr) {
        *out_reason = static_cast<MaintenanceEntryReason>(snapshot.reason_code);
    }
    return true;
}

[[noreturn]] void rebootIntoMaintenanceModeNow(MaintenanceEntryReason reason) {
    s_rtc_maint_token = makeMaintenanceToken(reason);
    esp_restart();
    while (true) {}
}

[[noreturn]] void rebootNormalNow() {
    clearMaintenanceToken(s_rtc_maint_token);
    esp_restart();
    while (true) {}
}

void scheduleDeferredReboot(bool into_maintenance,
                            MaintenanceEntryReason reason,
                            uint32_t delay_ms) {
    s_deferred_args.into_maintenance = into_maintenance;
    s_deferred_args.reason = reason;

    if (s_reboot_timer == nullptr) {
        esp_timer_create_args_t tcfg = {};
        tcfg.callback = &deferredRebootTimerCb;
        tcfg.arg = &s_deferred_args;
        tcfg.dispatch_method = ESP_TIMER_TASK;
        tcfg.name = "r2mote_reboot";
        if (esp_timer_create(&tcfg, &s_reboot_timer) != ESP_OK) {
            if (into_maintenance) {
                rebootIntoMaintenanceModeNow(reason);
            } else {
                rebootNormalNow();
            }
        }
    }
    esp_timer_stop(s_reboot_timer);
    esp_timer_start_once(s_reboot_timer, static_cast<uint64_t>(delay_ms) * 1000ULL);
}

bool verifyAndConfirmOtaBootSlot(bool all_self_tests_passed,
                                 bool* out_was_pending_verify,
                                 bool* out_marked_valid) {
    if (out_was_pending_verify) *out_was_pending_verify = false;
    if (out_marked_valid) *out_marked_valid = false;

    // Verify compiled sentinel integrity in .rodata_custom_desc without taking packed-member address
    R2MoteImageSentinel sentinel_copy{};
    const volatile uint8_t* raw_sentinel =
        reinterpret_cast<const volatile uint8_t*>(&g_r2mote_image_sentinel);
    auto* dst_bytes = reinterpret_cast<uint8_t*>(&sentinel_copy);
    for (size_t i = 0; i < sizeof(R2MoteImageSentinel); ++i) {
        dst_bytes[i] = raw_sentinel[i];
    }
    const bool sentinel_ok =
        (sentinel_copy.magic == kR2MoteSentinelMagic) &&
        (std::strcmp(sentinel_copy.role, roleSentinelName(activeCompiledRole())) == 0);

    const bool boot_healthy = all_self_tests_passed && sentinel_ok;

    const esp_partition_t* running = esp_ota_get_running_partition();
    if (running == nullptr) {
        return boot_healthy;
    }

    esp_ota_img_states_t ota_state = ESP_OTA_IMG_UNDEFINED;
    const esp_err_t st_err = esp_ota_get_state_partition(running, &ota_state);
    if (st_err == ESP_OK && ota_state == ESP_OTA_IMG_PENDING_VERIFY) {
        if (out_was_pending_verify) *out_was_pending_verify = true;
        if (boot_healthy) {
            const esp_err_t mark_err = esp_ota_mark_app_valid_cancel_rollback();
            if (mark_err == ESP_OK) {
                ESP_LOGI(kTag, "Self-tests passed; confirmed OTA partition '%s' valid",
                         running->label);
                if (out_marked_valid) *out_marked_valid = true;
                return true;
            }
            ESP_LOGE(kTag, "esp_ota_mark_app_valid_cancel_rollback failed: %s",
                     esp_err_to_name(mark_err));
            return false;
        } else {
            ESP_LOGE(kTag, "Self-tests FAILED on pending OTA slot '%s'; rolling back!",
                     running->label);
            esp_ota_mark_app_invalid_rollback_and_reboot();
            return false;
        }
    }

    if (out_marked_valid) *out_marked_valid = boot_healthy;
    return boot_healthy;
}

void populateFirmwareInfo(OperatingMode mode, FirmwareInfoSnapshot* out_info) {
    if (out_info == nullptr) {
        return;
    }
    *out_info = FirmwareInfoSnapshot{};
    out_info->role = activeCompiledRole();
    out_info->flash_mb = g_r2mote_image_sentinel.flash_mb;
    std::snprintf(out_info->fw_version, sizeof(out_info->fw_version), "%.*s",
                  static_cast<int>(sizeof(out_info->fw_version) - 1u),
                  g_r2mote_image_sentinel.fw_version);

    const esp_partition_t* running = esp_ota_get_running_partition();
    if (running != nullptr) {
        std::snprintf(out_info->running_partition, sizeof(out_info->running_partition),
                      "%.*s",
                      static_cast<int>(sizeof(out_info->running_partition) - 1u),
                      running->label);
        out_info->running_partition_addr = running->address;
        out_info->running_partition_size = running->size;
    }

    const esp_partition_t* next_ota = esp_ota_get_next_update_partition(nullptr);
    if (next_ota != nullptr) {
        std::snprintf(out_info->next_ota_partition, sizeof(out_info->next_ota_partition),
                      "%.*s",
                      static_cast<int>(sizeof(out_info->next_ota_partition) - 1u),
                      next_ota->label);
    }

    esp_efuse_mac_get_default(out_info->mac);
    out_info->sentinel_magic = g_r2mote_image_sentinel.magic;
    out_info->mode = mode;
    out_info->reset_reason_code = static_cast<uint32_t>(esp_reset_reason());
    out_info->uptime_ms = millis32();
}

uint32_t millis32() {
    return static_cast<uint32_t>(esp_timer_get_time() / 1000LL);
}

}  // namespace r2mote::hal
