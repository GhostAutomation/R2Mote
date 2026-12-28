#pragma once

#include <cstdint>

#include "r2mote_nvs.h"
#include "r2mote_types.h"

// R2Mote Lite CPU0 Bluepad32 / BTstack Wireless Gamepad HAL & CPU0<->CPU1 Bridge (Issue #14)
// Strictly isolated under #ifdef R2MOTE_ROLE_LITE so R2Mote RX (rx-4mb / rx-8mb) links
// ZERO Bluetooth or Bluepad32 symbols and incurs 0 B Flash / 0 B DRAM overhead.

namespace r2mote::hal {

#ifdef R2MOTE_ROLE_LITE

// Starts the dedicated CPU0 (PRO_CPU) BTstack + Bluepad32 wireless gamepad task in Normal Mode.
// NEVER called in Maintenance Mode so static BTDM controller DRAM stays released for Wi-Fi OTA.
bool startWirelessGamepadStackCpu0(const R2MoteConfig& initial_cfg);

// Thread-safe cross-core reader for CPU1 (#15 333 Hz CRSF uplink, CAN, & WebSerial).
// Evaluates the <250ms (240ms) Hop-1 freshness watchdog and 200ms neutral anti-lurch guard.
// Pass consume_clicks = true (default) from #15's CRSF/CAN loop to atomically consume rising
// button edges; pass consume_clicks = false from status/diagnostic snapshots.
GamepadState getLatestGamepadState(uint32_t now_ms, bool consume_clicks = true);

// Thread-safe cross-core rumble trigger for CPU1 (#15 Rumble Engine & WebSerial TEST_RUMBLE).
// Posts a single pre-allocated static btstack_context_callback_registration_t onto CPU0's
// btstack_run_loop_execute_on_main_thread() — never touches uni_hid_device_t from CPU1 and
// never consumes slots in Bluepad32's internal 8-slot callback ring buffer!
bool triggerGamepadRumble(uint8_t weak_mag, uint8_t strong_mag, uint16_t duration_ms);

// Tier 2 (#18 MAX3421E) wired / Xbox 360 wireless receiver override hook.
void setUsbGamepadOverride(bool active, const GamepadState* usb_state, uint32_t now_ms);

// Applies live NVS config updates (deadzone_pct, axis_inv_mask, lock_enabled, paired_mac)
// onto CPU0's Bluepad32 allowlist and normalization engine without rebooting.
void notifyGamepadConfigUpdated(const R2MoteConfig& updated_cfg);

// Forwards physical PAIR button (GPIO36) state & system armed lock from CPU1 supervisor to CPU0.
void pollGamepadSupervisor(uint32_t now_ms, bool raw_pair_pressed, bool is_system_armed);

bool isGamepadPairingActive();
bool consumeGamepadPairShortPress();

#else  // !R2MOTE_ROLE_LITE (R2Mote RX: 0 B RAM, 0 B Flash, 0 BT symbols)

inline bool startWirelessGamepadStackCpu0(const R2MoteConfig& /*initial_cfg*/) { return true; }

inline GamepadState getLatestGamepadState(uint32_t /*now_ms*/, bool /*consume_clicks*/ = true) {
    return GamepadState{};
}

inline bool triggerGamepadRumble(uint8_t /*weak_mag*/,
                                 uint8_t /*strong_mag*/,
                                 uint16_t /*duration_ms*/) {
    return false;
}

inline void setUsbGamepadOverride(bool /*active*/,
                                  const GamepadState* /*usb_state*/,
                                  uint32_t /*now_ms*/) {}

inline void notifyGamepadConfigUpdated(const R2MoteConfig& /*updated_cfg*/) {}

inline void pollGamepadSupervisor(uint32_t /*now_ms*/,
                                  bool /*raw_pair_pressed*/,
                                  bool /*is_system_armed*/) {}

inline bool isGamepadPairingActive() { return false; }
inline bool consumeGamepadPairShortPress() { return false; }

#endif  // R2MOTE_ROLE_LITE

}  // namespace r2mote::hal
