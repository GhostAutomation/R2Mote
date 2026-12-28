#pragma once

#include <cstddef>
#include <cstdint>

// CRC8 & Stock ExpressLRS v4 CRSF Control Frame Builders (#13 & #15)
// Authoritative Reference: ADR 0001 & ADR 0003

namespace r2mote {

// Standard CRSF frame CRC-8/DVB-S2 (polynomial 0xD5, init 0x00)
// Shared by CRSF frames AND R2Mote WebSerial "R2MOTE:<json>@<XX>" line framing!
uint8_t crc8DvbS2(const uint8_t* data, size_t len);

// CRSF 0x32 (CRSF_FRAMETYPE_COMMAND) inner command CRC-8 (polynomial 0xBA, init 0x00)
uint8_t crc8CrsfCommand(const uint8_t* data, size_t len);

// Builds the 9-byte Stock ExpressLRS v4 CRSF RX_BIND command frame (0x32 / 0x10 / 0x01)
// honored by both RXEndpoint.cpp and TXModuleEndpoint.cpp (Internal RX_AS_TX).
// Returns 9 bytes written into out_frame.
size_t buildCrsfRxBindFrame(uint8_t out_frame[9], uint8_t dest_addr = 0xEC);

// Builds the 8-byte CRSF PARAMETER_WRITE (0x2D) frame to 0xEE (CRSF_TRANSMITTER)
// triggering ExpressLRS TX Wi-Fi update mode on Internal RX_AS_TX modules.
// Note: Stock ELRS v4 TX parameter index 0x0E / Lua Wi-Fi command hook; #15's full
// parameter enumeration can override the registered runtime trigger callback.
size_t buildCrsfElrsTxWifiFrame(uint8_t out_frame[8], uint8_t wifi_param_num = 0x0E, uint8_t action_val = 0x01);

// Builds the 6-byte CRSF 'b','l' UART reboot-to-bootloader frame ([0xEC, 0x04, 0x32, 'b', 'l', crc8])
// for factory TARGET_RX -> Internal RX_AS_TX flashing on Lite and all updates on R2Mote RX.
size_t buildCrsfBootloaderFrame(uint8_t out_frame[6]);

}  // namespace r2mote
