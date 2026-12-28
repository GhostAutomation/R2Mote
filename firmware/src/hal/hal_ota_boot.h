#pragma once

#include <cstdint>

#include "r2mote_sentinel.h"
#include "r2mote_types.h"

namespace r2mote::hal {

// Reads and immediately clears the RTC_NOINIT_ATTR Maintenance Mode token.
// Returns true ONLY on a software warm reset (ESP_RST_SW) carrying a valid XOR-verified token.
bool consumeMaintenanceBootToken(MaintenanceEntryReason* out_reason = nullptr);

// Writes the RTC_NOINIT_ATTR Maintenance Mode token and calls esp_restart() immediately (< 300 ms).
[[noreturn]] void rebootIntoMaintenanceModeNow(MaintenanceEntryReason reason);

// Clears any RTC_NOINIT_ATTR token and calls esp_restart() immediately.
[[noreturn]] void rebootNormalNow();

// Schedules a clean reboot after delay_ms (allowing HTTP / UART0 TX buffers to flush first).
void scheduleDeferredReboot(bool into_maintenance,
                            MaintenanceEntryReason reason = MaintenanceEntryReason::None,
                            uint32_t delay_ms = 120);

// Checks ESP_OTA_IMG_PENDING_VERIFY and calls esp_ota_mark_app_valid_cancel_rollback()
// ONLY when all_self_tests_passed is true (rolling back immediately if self-tests failed).
bool verifyAndConfirmOtaBootSlot(bool all_self_tests_passed,
                                 bool* out_was_pending_verify,
                                 bool* out_marked_valid);

void populateFirmwareInfo(OperatingMode mode, FirmwareInfoSnapshot* out_info);

uint32_t millis32();

}  // namespace r2mote::hal
