#pragma once

#include <cstdint>

#include "r2mote_crsf_link.h"
#include "r2mote_nvs.h"
#include "r2mote_types.h"

// CPU1 420,000 Baud Full-Duplex ExpressLRS v4 CRSF UART1 HAL & Task Hooks (#15, #16, #17)
// Authoritative References: ADR 0001, ADR 0002, ADR 0003, ADR 0004, ADR 0005

namespace r2mote::hal {

using ElrsWifiTriggerHook = bool (*)();

// Initializes UART1 (GPIO16 RX / GPIO17 TX, CONFIG_UART_ISR_IN_IRAM=y) at 420,000 baud.
bool initElrsUart1(uint32_t baud_rate = CrsfConst::kBaudRate);

// Starts the dedicated CPU1 (APP_CPU) 333 Hz (3 ms) CRSF link & Rumble Engine real-time task
// in Normal Mode and kicks off non-blocking ExpressLRS v4 boot parameter enforcement.
bool startElrsCrsfLinkTaskCpu1(const R2MoteConfig& initial_cfg);

// Non-blocking UART1 CRSF parameter & telemetry poll for Maintenance Mode (discovers the
// attached ELRS TX module's Enable WiFi field ID without emitting 333 Hz 0x16 RC frames).
void pollElrsManagementInMaintenance(uint32_t now_ms, const R2MoteConfig& cfg);

// Applies live NVS configuration updates (rumble toggles, telem_ratio, tx_pwr_mw, fs_timeout_ms)
// onto the CPU1 CRSF & Rumble engines without rebooting.
void notifyElrsConfigUpdated(const R2MoteConfig& updated_cfg);

// Updates the latest sampled ADC_PWR rail (Lite 1S vbat_mV + % for OperatorLowBattery rumble;
// RX rxVin_mV for CRSF 0x80 slot 0x5203 & 0x08 BATTERY_SENSOR).
void notifyElrsPowerRail(uint16_t power_rail_mv, uint8_t lite_battery_pct);

// Atomically populates rf_linked, rf_lq_pct, rf_rssi_dbm, telemetry (and RX gamepad/failsafe/armed)
// into *out_health for supervisor LED, WebSerial GET_STATUS, Maintenance /api/status, & #16 OSD.
void syncElrsHealthSnapshot(uint32_t now_ms, SystemHealthState* out_health);

// #16 R2Mote RX CAN Bridge & Diagnostic OSD Hook:
// Thread-safe reader returning the reconstructed GamepadState (4 sticks, 2 triggers, 16-bit
// buttons, rising-edge clicked_buttons atomically cleared when consume_clicks == true, pad
// battery_pct, connected, armed, last_packet_ms), reserved Pro CH10..12, and Hop-2 failsafe flag.
CrsfRxControlSnapshot getLatestElrsRxControlSnapshot(uint32_t now_ms, bool consume_clicks = true);

// #16 R2Mote RX CAN Telemetry Hook (0x300 BatteryState, 0x310 DroidTelemetry, 0x311 SoundTelemetry):
// Thread-safe writer updating outbound DroidTelemetryState on RX (marks only changed 0x5200..0x520F
// slots dirty for <= 5 Hz FIFO-safe 0x80 (0xF2) transmission + 1 Hz refresh; preserves rx_vin_mv
// sampled from GPIO34 ADC_PWR when telemetry.rx_vin_mv == 0).
void updateRxDroidTelemetry(const DroidTelemetryState& telemetry);
void markRxCustomTelemetrySlotsDirty(bool custom0, bool custom1);

// Thread-safe reader returning the latest DroidTelemetryState (decoded 0x80/0x08/0x21 on Lite;
// scheduled outbound state on RX) for #16 shared OSD and #17 status telemetry.
DroidTelemetryState getLatestDroidTelemetryState();

// Reserved hook for R2Mote Pro CH10..CH12 proportional/switch channels on TX.
void setLiteProAuxChannels(const uint16_t pro_aux[3]);

// Registers an optional override hook for triggering ELRS TX Wi-Fi mode.
void registerElrsWifiTriggerHook(ElrsWifiTriggerHook hook);

// Transmits 9-byte CRSF RX_BIND (0x32/0x10/0x01) on UART1 (disarmed short press on BIND/WIFI).
bool sendElrsRxBindCommand();

// Triggers ELRS Internal RX_AS_TX Wi-Fi portal via discovered Enable WiFi field ID (or fallback 0x0E).
bool triggerElrsTxWifiMode();

// Suspends the 333 Hz CRSF task cleanly, locks RX outputs in Failsafe, sends CRSF 'b','l'
// reboot-to-bootloader, and bridges 420,000 baud UART0 <-> UART1 until board reset.
[[noreturn]] void enterElrsUsbPassthroughForever();

}  // namespace r2mote::hal
