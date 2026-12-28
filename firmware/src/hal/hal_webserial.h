#pragma once

#include "r2mote_types.h"

namespace r2mote::hal {

// Initializes UART0 (GPIO1 TX / GPIO3 RX) at 115,200 baud for non-blocking framed WebSerial.
bool initWebSerialUart0(uint32_t baud_rate = 115200u);

// Non-blocking poll (0 tick wait): reads available UART0 bytes, processes complete
// "R2MOTE:<json>[@XX]" lines in < 100 ms, and executes requested config/mode actions.
void pollWebSerialUart0(const SystemHealthState& current_status);

}  // namespace r2mote::hal
