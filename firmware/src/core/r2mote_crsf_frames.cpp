#include "r2mote_crsf_frames.h"

namespace r2mote {

namespace {

uint8_t computeCrc8Poly(const uint8_t* data, size_t len, uint8_t poly) {
    uint8_t crc = 0;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit) {
            if ((crc & 0x80u) != 0) {
                crc = static_cast<uint8_t>((crc << 1) ^ poly);
            } else {
                crc = static_cast<uint8_t>(crc << 1);
            }
        }
    }
    return crc;
}

}  // namespace

uint8_t crc8DvbS2(const uint8_t* data, size_t len) {
    return computeCrc8Poly(data, len, 0xD5u);
}

uint8_t crc8CrsfCommand(const uint8_t* data, size_t len) {
    return computeCrc8Poly(data, len, 0xBAu);
}

size_t buildCrsfRxBindFrame(uint8_t out_frame[9], uint8_t dest_addr) {
    // Standard 9-byte CRSF COMMAND (0x32) -> SUBCMD_RX (0x10) -> SUBCMD_RX_BIND (0x01)
    // Layout: [sync=dest, len=7, type=0x32, dest=dest, orig=0xEA, subcmd=0x10, action=0x01, cmd_crc_ba, crc_d5]
    out_frame[0] = dest_addr;
    out_frame[1] = 0x07u;
    out_frame[2] = 0x32u;       // CRSF_FRAMETYPE_COMMAND
    out_frame[3] = dest_addr;   // 0xEC (CRSF_RECEIVER) or 0xEE (CRSF_TRANSMITTER)
    out_frame[4] = 0xEAu;       // CRSF_ADDRESS_RADIO_TRANSMITTER
    out_frame[5] = 0x10u;       // CRSF_COMMAND_SUBCMD_RX
    out_frame[6] = 0x01u;       // CRSF_COMMAND_SUBCMD_RX_BIND
    out_frame[7] = crc8CrsfCommand(&out_frame[2], 5);  // poly 0xBA over [type..action]
    out_frame[8] = crc8DvbS2(&out_frame[2], 6);        // poly 0xD5 over [type..cmd_crc]
    return 9u;
}

size_t buildCrsfElrsTxWifiFrame(uint8_t out_frame[8], uint8_t wifi_param_num, uint8_t action_val) {
    // Extended CRSF PARAMETER_WRITE (0x2D) to 0xEE (CRSF_ADDRESS_CRSF_TRANSMITTER)
    // Layout: [sync=0xEE, len=6, type=0x2D, dest=0xEE, orig=0xEA, param_num, value, crc_d5]
    out_frame[0] = 0xEEu;
    out_frame[1] = 0x06u;
    out_frame[2] = 0x2Du;  // CRSF_FRAMETYPE_PARAMETER_WRITE
    out_frame[3] = 0xEEu;  // CRSF_ADDRESS_CRSF_TRANSMITTER
    out_frame[4] = 0xEAu;  // CRSF_ADDRESS_RADIO_TRANSMITTER
    out_frame[5] = wifi_param_num;
    out_frame[6] = action_val;
    out_frame[7] = crc8DvbS2(&out_frame[2], 5);
    return 8u;
}

size_t buildCrsfBootloaderFrame(uint8_t out_frame[6]) {
    // Stock ExpressLRS TARGET_RX reboot-to-bootloader command ('b', 'l')
    // Layout: [0xEC, 0x04, 0x32, 'b', 'l', crc_d5]
    out_frame[0] = 0xECu;
    out_frame[1] = 0x04u;
    out_frame[2] = 0x32u;
    out_frame[3] = static_cast<uint8_t>('b');
    out_frame[4] = static_cast<uint8_t>('l');
    out_frame[5] = crc8DvbS2(&out_frame[2], 3);
    return 6u;
}

}  // namespace r2mote
