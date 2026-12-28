#pragma once

#include <cstdint>

#include "r2mote_led.h"
#include "r2mote_nvs.h"
#include "r2mote_rx_bridge.h"
#include "r2mote_types.h"

// R2Mote RX Onboard ESP-IDF TWAI CAN Bridge HAL (GPIO4 TX / GPIO36 RX, 125k-1M — Issue #16)
// Authoritative References: ADR 0004, ADR 0006, ADR 0007
//
// Strictly isolated under #ifdef R2MOTE_ROLE_RX so R2Mote Lite incurs 0 B Flash / 0 B RAM.
// NEVER started in Maintenance Mode (leaving GPIO4 locked recessive HIGH per #13).

namespace r2mote::hal {

struct RxCanRuntimeStatus {
    bool twai_running = false;
    bool bus_off_recovering = false;
    RxControlPhase phase = RxControlPhase::AwaitingInitialLink;
    bool failsafe_active = true;
    bool anti_lurch_hold = false;
    bool ever_linked = false;
    LedPattern recommended_led = LedPattern::DisarmedSearching;
    uint32_t bus_off_recoveries = 0;
};

#ifdef R2MOTE_ROLE_RX

// Installs & starts ESP-IDF TWAI on PIN_CAN_TX (GPIO4) / PIN_CAN_RX (GPIO36) at cfg.can_kbps
// and spawns the CPU1 2 ms CAN bridge & C2B5 telemetry snooping task in Normal Driving Mode.
bool startRxCanBridgeTaskCpu1(const R2MoteConfig& initial_cfg);

// Applies live NVS configuration updates (can_rate_hz, fs_timeout_ms, deadzone_pct, and
// disarmed can_kbps bitrate switch) without rebooting.
void notifyRxCanConfigUpdated(const R2MoteConfig& updated_cfg);

// Forwards sampled GPIO34 ADC_PWR rxVin_mV into the RX telemetry snooper -> CRSF 0x5203 [31:16].
void notifyRxCanPowerRail(uint16_t rx_vin_mv);

// Synchronizes live RX Hop-2 failsafe, anti-lurch, LED recommendation, & CAN-snooped telemetry
// into *out_health (and *out_rx_status if non-null) for CPU1 supervisor, WebSerial, & OSD.
void syncRxCanBridgeHealth(uint32_t now_ms,
                           SystemHealthState* out_health,
                           RxCanRuntimeStatus* out_rx_status = nullptr);

// Cleanly stops TWAI and locks GPIO4 recessive HIGH before entering ELRS USB passthrough.
void stopRxCanBridgeForFailsafeLock();

#else  // !R2MOTE_ROLE_RX (R2Mote Lite no-ops)

inline bool startRxCanBridgeTaskCpu1(const R2MoteConfig& /*initial_cfg*/) { return true; }
inline void notifyRxCanConfigUpdated(const R2MoteConfig& /*updated_cfg*/) {}
inline void notifyRxCanPowerRail(uint16_t /*rx_vin_mv*/) {}
inline void syncRxCanBridgeHealth(uint32_t /*now_ms*/,
                                  SystemHealthState* /*out_health*/,
                                  RxCanRuntimeStatus* /*out_rx_status*/ = nullptr) {}
inline void stopRxCanBridgeForFailsafeLock() {}

#endif  // R2MOTE_ROLE_RX

}  // namespace r2mote::hal
