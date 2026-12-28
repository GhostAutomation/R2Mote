#pragma once

namespace r2mote::hal {

// Immediately locks R2Mote RX buses in safe Failsafe (CAN_TX = recessive HIGH, PWM1..4 = LOW).
// No-op on R2Mote Lite; allocates 0 B of heap.
void lockRxOutputsInFailsafe();

// Configures GPIO2 status LED, GPIO35 BIND/WIFI button, and (on Lite) GPIO36 PAIR button.
bool initUiGpios();

void setStatusLedLevel(bool on);
bool readBindWifiButtonPressed();
bool readPairButtonPressed();

}  // namespace r2mote::hal
