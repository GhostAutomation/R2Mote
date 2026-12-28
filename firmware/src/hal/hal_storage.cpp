#include "hal/hal_storage.h"

#include "esp_littlefs.h"
#include "esp_log.h"

namespace r2mote::hal {

namespace {

constexpr const char* kTag = "r2mote_lfs";
constexpr const char* kBasePath = "/lfs";
constexpr const char* kPartitionLabel = "spiffs";
bool s_mounted = false;

}  // namespace

bool initLittleFs(uint32_t* out_total_bytes, uint32_t* out_used_bytes) {
    if (!s_mounted) {
        esp_vfs_littlefs_conf_t conf = {};
        conf.base_path = kBasePath;
        conf.partition_label = kPartitionLabel;
        conf.format_if_mount_failed = true;
        conf.dont_mount = false;

        const esp_err_t err = esp_vfs_littlefs_register(&conf);
        if (err != ESP_OK) {
            ESP_LOGE(kTag, "LittleFS mount failed on '%s': %s",
                     kPartitionLabel, esp_err_to_name(err));
            return false;
        }
        s_mounted = true;
    }

    uint32_t total = 0;
    uint32_t used = 0;
    if (!queryLittleFsUsage(&total, &used)) {
        return false;
    }
    if (out_total_bytes != nullptr) *out_total_bytes = total;
    if (out_used_bytes != nullptr) *out_used_bytes = used;
    ESP_LOGI(kTag, "LittleFS mounted at %s (%u / %u bytes used)",
             kBasePath, static_cast<unsigned>(used), static_cast<unsigned>(total));
    return true;
}

bool queryLittleFsUsage(uint32_t* out_total_bytes, uint32_t* out_used_bytes) {
    if (!s_mounted) {
        return false;
    }
    size_t total = 0;
    size_t used = 0;
    if (esp_littlefs_info(kPartitionLabel, &total, &used) != ESP_OK) {
        return false;
    }
    if (out_total_bytes != nullptr) *out_total_bytes = static_cast<uint32_t>(total);
    if (out_used_bytes != nullptr) *out_used_bytes = static_cast<uint32_t>(used);
    return true;
}

}  // namespace r2mote::hal
