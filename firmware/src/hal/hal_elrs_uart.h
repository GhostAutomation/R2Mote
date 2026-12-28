#pragma once

#include <cstdint>

namespace r2mote::hal {

using ElrsWifiTriggerHook = bool (*)();

// Initializes UART1 (GPIO16 RX / GPIO17 TX) at 420,000 baud for Stock ExpressLRS v4 CRSF.
bool initElrsUart1(uint32_t baud_rate = 420000u);

// Registers an optional #15 CRSF router hook for triggering ELRS TX Wi-Fi mode.
void registerElrsWifiTriggerHook(ElrsWifiTriggerHook hook);

// Transmits 9-byte CRSF RX_BIND (0x32/0x10/0x01) on UART1 (disarmed short press on BIND/WIFI).
bool sendElrsRxBindCommand();

// Triggers ELRS Internal RX_AS_TX Wi-Fi portal via registered hook or CRSF 0x2D PARAMETER_WRITE.
bool triggerElrsTxWifiMode();

// Enters transparent 420,000 baud USB-to-ELRS passthrough after sending CRSF 'b','l' reboot frame.
// Locks RX outputs in Failsafe and runs until board reset.
[[noreturn]] void enterElrsUsbPassthroughForever();

}  // namespace r2mote::hal
