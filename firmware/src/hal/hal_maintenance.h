#pragma once

#include <cstdint>

#include "r2mote_nvs.h"
#include "r2mote_types.h"

namespace r2mote::hal {

constexpr uint32_t kMaintenanceIdleTimeoutMs = 300000u;  // 5 minutes (300,000 ms)

// Initializes Wi-Fi-only Maintenance Mode:
//   1. Releases unused BTDM controller RAM on Lite (zero Bluetooth initialized!)
//   2. Locks R2Mote RX outputs in safe Failsafe
//   3. Starts WPA2 SoftAP (10.0.0.1, R2Mote-Lite-XXXX / R2Mote-RX-XXXX) or STA with SoftAP fallback
//   4. Starts mDNS (r2mote-lite.local / r2mote-rx.local)
//   5. Starts esp_http_server (/api/info, /api/config, /api/status, /api/rumble/test,
//      /api/elrs/wifi, /api/reboot, /update)
bool startMaintenanceModeServices(const R2MoteConfig& cfg, SystemHealthState* status_ptr);

// Returns remaining milliseconds before the 5-minute HTTP inactivity auto-reboot fires.
uint32_t getMaintenanceIdleRemainingMs(uint32_t now_ms);

// Returns true when 5 minutes have elapsed with zero HTTP/OTA client activity.
bool shouldAutoExitMaintenanceMode(uint32_t now_ms);

}  // namespace r2mote::hal
