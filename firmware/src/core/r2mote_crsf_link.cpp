#include "r2mote_crsf_link.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace r2mote {

namespace {

constexpr uint16_t kElrsCrc16Poly = 0x3D65u;
constexpr uint32_t kParamWriteSettleMs = 20u;

uint16_t calcElrsOtaCrc16(const uint8_t* data, size_t len) {
    uint16_t crc = 0;
    for (size_t i = 0; i < len; ++i) {
        crc ^= static_cast<uint16_t>(data[i]) << 8;
        for (int b = 0; b < 8; ++b) {
            if ((crc & 0x8000u) != 0) {
                crc = static_cast<uint16_t>((crc << 1) ^ kElrsCrc16Poly);
            } else {
                crc = static_cast<uint16_t>(crc << 1);
            }
        }
    }
    return crc;
}

// ExpressLRS OTA.cpp PackUInt11ToChannels4x10 (with Decimate11to10_Div2)
void packOta4x10Div2(const uint16_t src11[4], uint8_t out_5[5]) {
    std::memset(out_5, 0, 5);
    uint8_t* dest = out_5;
    unsigned dest_shift = 0;
    for (unsigned ch = 0; ch < 4; ++ch) {
        const unsigned ch_val = static_cast<unsigned>((src11[ch] >> 1) & 0x3FFu);
        *dest++ |= static_cast<uint8_t>((ch_val << dest_shift) & 0xFFu);
        const unsigned src_bits_left = 10u - 8u + dest_shift;
        *dest = static_cast<uint8_t>(ch_val >> (10u - src_bits_left));
        dest_shift = src_bits_left;
    }
}

// ExpressLRS OTA.cpp UnpackChannels4x10ToUInt11
void unpackOta4x10ToUInt11(const uint8_t in_5[5], uint16_t out_11[4]) {
    uint8_t bits_merged = 0;
    uint32_t read_value = 0;
    unsigned read_idx = 0;
    for (unsigned n = 0; n < 4; ++n) {
        while (bits_merged < 10u) {
            read_value |= static_cast<uint32_t>(in_5[read_idx++]) << bits_merged;
            bits_merged += 8u;
        }
        out_11[n] = static_cast<uint16_t>((read_value & 0x3FFu) << 1);
        read_value >>= 10u;
        bits_merged -= 10u;
    }
}

char asciiLower(char c) {
    return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
}

bool strEqualsIgnoreCase(const char* a, const char* b) {
    if (a == nullptr || b == nullptr) {
        return false;
    }
    while (*a != '\0' && *b != '\0') {
        if (asciiLower(*a) != asciiLower(*b)) {
            return false;
        }
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

bool strContainsIgnoreCase(const char* haystack, const char* needle) {
    if (haystack == nullptr || needle == nullptr || *needle == '\0') {
        return false;
    }
    const size_t nlen = std::strlen(needle);
    for (const char* p = haystack; *p != '\0'; ++p) {
        size_t i = 0;
        while (i < nlen && p[i] != '\0' && asciiLower(p[i]) == asciiLower(needle[i])) {
            ++i;
        }
        if (i == nlen) {
            return true;
        }
    }
    return false;
}

// Iterates semicolon-delimited options ("Opt0;Opt1;Opt2") and returns index matching predicate, or -1.
template <typename Pred>
int findSelectionOption(const char* options_str, Pred&& pred) {
    if (options_str == nullptr) {
        return -1;
    }
    int idx = 0;
    const char* p = options_str;
    while (true) {
        const char* sep = p;
        while (*sep != '\0' && *sep != ';') {
            ++sep;
        }
        char label[48] = {};
        const size_t copy_len = std::min<size_t>(static_cast<size_t>(sep - p), sizeof(label) - 1u);
        std::memcpy(label, p, copy_len);
        label[copy_len] = '\0';

        // Trim leading spaces
        const char* trimmed = label;
        while (*trimmed == ' ') {
            ++trimmed;
        }
        if (pred(trimmed)) {
            return idx;
        }
        if (*sep == '\0') {
            break;
        }
        p = sep + 1;
        ++idx;
    }
    return -1;
}

bool optionStartsWithToken(const char* opt, const char* prefix) {
    const size_t plen = std::strlen(prefix);
    for (size_t i = 0; i < plen; ++i) {
        if (opt[i] == '\0' || asciiLower(opt[i]) != asciiLower(prefix[i])) {
            return false;
        }
    }
    const char next = opt[plen];
    return (next == '\0' || next == ' ' || next == '(');
}

int8_t negU8RssiToDbm(uint8_t neg_dbm) {
    if (neg_dbm == 0u) {
        return -120;
    }
    const uint8_t capped = std::min<uint8_t>(neg_dbm, 127u);
    return static_cast<int8_t>(-static_cast<int>(capped));
}

uint8_t packLevelToPctEstimate(const BatteryPackTelemetry& b) {
    if (!b.present) {
        return 127u;
    }
    if (b.pct <= 100u) {
        return b.pct;
    }
    switch (b.level & 0x03u) {
        case 0u: return 15u;  // Low
        case 1u: return 50u;  // Medium
        case 2u: return 90u;  // High
        default: return 127u;
    }
}

}  // namespace

// ---------------------------------------------------------------------------
// 1. Uplink 0x16 (Full Res 12ch Mixed) Codec & ExpressLRS OTA Reference Math
// ---------------------------------------------------------------------------

uint16_t elrsFmap(uint16_t x, uint16_t in_min, uint16_t in_max, uint16_t out_min, uint16_t out_max) {
    const int32_t num = static_cast<int32_t>(x - in_min) * static_cast<int32_t>(out_max - out_min) * 2;
    const int32_t den = static_cast<int32_t>(in_max - in_min);
    const int32_t result = (num / den + static_cast<int32_t>(out_min) * 2 + 1) / 2;
    if (result < 0) return 0u;
    if (result > 65535) return 65535u;
    return static_cast<uint16_t>(result);
}

uint16_t elrsCrsfToUint10(uint16_t ch11) {
    const uint16_t clamped = std::max(CrsfConst::kChannelStdMin,
                                      std::min(CrsfConst::kChannelStdMax, ch11));
    return elrsFmap(clamped, CrsfConst::kChannelStdMin, CrsfConst::kChannelStdMax, 0u, 1023u);
}

uint16_t elrsUint10ToCrsf(uint16_t val10) {
    const uint16_t clamped = std::min<uint16_t>(val10, 1023u);
    return elrsFmap(clamped, 0u, 1023u, CrsfConst::kChannelStdMin, CrsfConst::kChannelStdMax);
}

uint16_t encodeStickToCrsf11(int16_t axis) {
    if (axis == 0) {
        return CrsfConst::kChannelMid;  // Exact 992 neutral
    }
    if (axis < 0) {
        const int32_t mag = std::min<int32_t>(32767, -static_cast<int32_t>(axis));
        // Span below 992: 992 - 172 = 820 ticks
        const uint16_t delta = static_cast<uint16_t>((mag * 820 + 16383) / 32767);
        return static_cast<uint16_t>(CrsfConst::kChannelMid - delta);
    }
    const int32_t mag = std::min<int32_t>(32767, static_cast<int32_t>(axis));
    // Span above 992: 1811 - 992 = 819 ticks
    const uint16_t delta = static_cast<uint16_t>((mag * 819 + 16383) / 32767);
    return static_cast<uint16_t>(CrsfConst::kChannelMid + delta);
}

int16_t decodeStickFromCrsf11(uint16_t ch11) {
    if (ch11 == CrsfConst::kChannelMid) {
        return 0;
    }
    if (ch11 < CrsfConst::kChannelMid) {
        if (ch11 <= CrsfConst::kChannelStdMin) {
            return -32767;
        }
        const int32_t delta = static_cast<int32_t>(CrsfConst::kChannelMid - ch11);  // 1..819
        const int32_t mag = (delta * 32767 + 410) / 820;
        return static_cast<int16_t>(-std::min<int32_t>(32767, mag));
    }
    // Note: +32767 -> 1811 -> (1811 >> 1) << 1 = 1810 over OTA_Packet8_s, or 1811 on raw/UINT10_to_CRSF
    if (ch11 >= 1810u) {
        return 32767;
    }
    const int32_t delta = static_cast<int32_t>(ch11 - CrsfConst::kChannelMid);  // 1..817
    const int32_t mag = (delta * 32767 + 409) / 818;
    return static_cast<int16_t>(std::min<int32_t>(32767, mag));
}

void packCrsf16Channels(const uint16_t channels[16], uint8_t out_22[22]) {
    std::memset(out_22, 0, 22);
    uint32_t bitbuf = 0;
    uint32_t bits_in_buf = 0;
    size_t out_idx = 0;
    for (size_t i = 0; i < 16u; ++i) {
        const uint32_t val = static_cast<uint32_t>(channels[i] & CrsfConst::kChannelRawMax);
        bitbuf |= (val << bits_in_buf);
        bits_in_buf += 11u;
        while (bits_in_buf >= 8u && out_idx < 22u) {
            out_22[out_idx++] = static_cast<uint8_t>(bitbuf & 0xFFu);
            bitbuf >>= 8u;
            bits_in_buf -= 8u;
        }
    }
}

void unpackCrsf16Channels(const uint8_t in_22[22], uint16_t out_channels[16]) {
    uint32_t bitbuf = 0;
    uint32_t bits_in_buf = 0;
    size_t in_idx = 0;
    for (size_t i = 0; i < 16u; ++i) {
        while (bits_in_buf < 11u && in_idx < 22u) {
            bitbuf |= (static_cast<uint32_t>(in_22[in_idx++]) << bits_in_buf);
            bits_in_buf += 8u;
        }
        out_channels[i] = static_cast<uint16_t>(bitbuf & CrsfConst::kChannelRawMax);
        bitbuf >>= 11u;
        bits_in_buf -= 11u;
    }
}

size_t encodeCrsfRcChannelsFrame(const GamepadState& state,
                                 uint8_t out_frame[CrsfConst::kRcFrame23WireSize],
                                 const uint16_t pro_aux[3],
                                 bool include_status_byte,
                                 uint8_t sync_byte) {
    uint16_t ch[16] = {};
    // CH1..CH4: 4 sticks (333 Hz, 10-bit OTA)
    ch[0] = encodeStickToCrsf11(state.lx);
    ch[1] = encodeStickToCrsf11(state.ly);
    ch[2] = encodeStickToCrsf11(state.rx);
    ch[3] = encodeStickToCrsf11(state.ry);

    // CH5..CH8: Atomic chHigh when isHighAux == false (166.5 Hz, zero chord tearing!)
    ch[4] = static_cast<uint16_t>(std::min<uint16_t>(state.lt, 1023u) << 1);
    ch[5] = static_cast<uint16_t>(std::min<uint16_t>(state.rt, 1023u) << 1);
    ch[6] = static_cast<uint16_t>(static_cast<uint16_t>(state.buttonsLo()) << 1);
    ch[7] = static_cast<uint16_t>(static_cast<uint16_t>(state.buttonsHi()) << 1);

    // CH9..CH12: chHigh when isHighAux == true (166.5 Hz)
    ch[8] = static_cast<uint16_t>(static_cast<uint16_t>(state.battery_pct) << 1);
    ch[9] = (pro_aux != nullptr) ? static_cast<uint16_t>(pro_aux[0] & CrsfConst::kChannelRawMax)
                                 : CrsfConst::kChannelMid;
    ch[10] = (pro_aux != nullptr) ? static_cast<uint16_t>(pro_aux[1] & CrsfConst::kChannelRawMax)
                                  : CrsfConst::kChannelMid;
    ch[11] = (pro_aux != nullptr) ? static_cast<uint16_t>(pro_aux[2] & CrsfConst::kChannelRawMax)
                                  : CrsfConst::kChannelMid;

    // CH13..CH16: CH14 (ch[13]) mirrors BIT_to_CRSF(armed) per ExpressLRS v4 OTA.cpp
    ch[12] = CrsfConst::kChannelMid;
    ch[13] = state.armed ? CrsfConst::kChannelVal2000 : CrsfConst::kChannelVal1000;
    ch[14] = CrsfConst::kChannelMid;
    ch[15] = CrsfConst::kChannelMid;

    out_frame[0] = sync_byte;
    out_frame[2] = CrsfConst::kFrameRcChannelsPacked;
    packCrsf16Channels(ch, &out_frame[3]);

    if (include_status_byte) {
        out_frame[1] = 25u;  // 1 (type) + 23 (payload) + 1 (crc)
        out_frame[25] = state.armed ? CrsfConst::kChannelsStatusArmed : 0x00u;
        out_frame[26] = crc8DvbS2(&out_frame[2], 24u);
        return CrsfConst::kRcFrame23WireSize;
    }

    out_frame[1] = 24u;  // 1 (type) + 22 (payload) + 1 (crc)
    out_frame[25] = crc8DvbS2(&out_frame[2], 23u);
    return CrsfConst::kRcFrame22WireSize;
}

bool decodeCrsfRcChannelsPayload(const uint8_t* payload,
                                 size_t payload_len,
                                 uint32_t now_ms,
                                 GamepadState* out_state,
                                 uint16_t out_pro_aux[3]) {
    if (payload == nullptr || out_state == nullptr) {
        return false;
    }
    if (payload_len != CrsfConst::kRcPayload22Bytes &&
        payload_len != CrsfConst::kRcPayload23Bytes) {
        return false;
    }

    uint16_t ch[16] = {};
    unpackCrsf16Channels(payload, ch);

    GamepadState st{};
    st.lx = decodeStickFromCrsf11(ch[0]);
    st.ly = decodeStickFromCrsf11(ch[1]);
    st.rx = decodeStickFromCrsf11(ch[2]);
    st.ry = decodeStickFromCrsf11(ch[3]);
    st.lt = std::min<uint16_t>(static_cast<uint16_t>(ch[4] >> 1), 1023u);
    st.rt = std::min<uint16_t>(static_cast<uint16_t>(ch[5] >> 1), 1023u);

    const uint8_t btn_lo = static_cast<uint8_t>((ch[6] >> 1) & 0xFFu);
    const uint8_t btn_hi = static_cast<uint8_t>((ch[7] >> 1) & 0xFFu);
    st.buttons = static_cast<uint16_t>(static_cast<uint16_t>(btn_lo) |
                                       (static_cast<uint16_t>(btn_hi) << 8));
    st.clicked_buttons = 0;

    const uint16_t bat_raw = static_cast<uint16_t>(ch[8] >> 1);
    st.battery_pct = (bat_raw <= 100u || bat_raw == 255u)
                         ? static_cast<uint8_t>(bat_raw)
                         : 255u;

    st.transport = GamepadTransport::None;
    st.connected = true;
    if (payload_len == CrsfConst::kRcPayload23Bytes) {
        st.armed = (payload[22] & CrsfConst::kChannelsStatusArmed) != 0u;
    } else {
        // Standard 22B Stock ExpressLRS v4 RX output places BIT_to_CRSF(isArmed) in CH14 (ch[13])
        st.armed = (ch[13] > CrsfConst::kChannelMid);
    }
    st.last_packet_ms = now_ms;

    *out_state = st;
    if (out_pro_aux != nullptr) {
        out_pro_aux[0] = ch[9];
        out_pro_aux[1] = ch[10];
        out_pro_aux[2] = ch[11];
    }
    return true;
}

void simulateElrsOta8Pack12chMixed(const uint8_t tx_crsf_frame[CrsfConst::kRcFrame23WireSize],
                                   bool is_high_aux,
                                   ElrsSimulatedOta8Packet* out_ota8) {
    if (out_ota8 == nullptr) {
        return;
    }
    *out_ota8 = ElrsSimulatedOta8Packet{};

    uint16_t ch[16] = {};
    unpackCrsf16Channels(&tx_crsf_frame[3], ch);

    const bool is_armed = (tx_crsf_frame[1] >= 25u)
                              ? ((tx_crsf_frame[25] & CrsfConst::kChannelsStatusArmed) != 0u)
                              : (ch[4] > CrsfConst::kChannelMid);

    out_ota8->header = static_cast<uint8_t>((is_armed ? 0x01u : 0x00u) |
                                            (is_high_aux ? 0x02u : 0x00u));
    packOta4x10Div2(&ch[0], out_ota8->ch_low);
    packOta4x10Div2(is_high_aux ? &ch[8] : &ch[4], out_ota8->ch_high);
    const uint16_t crc = calcElrsOtaCrc16(reinterpret_cast<const uint8_t*>(out_ota8), 11u);
    out_ota8->crc16_le[0] = static_cast<uint8_t>(crc & 0xFFu);
    out_ota8->crc16_le[1] = static_cast<uint8_t>((crc >> 8) & 0xFFu);
}

bool simulateElrsOta8Unpack12chMixed(const ElrsSimulatedOta8Packet& ota8,
                                     uint16_t rx_channel_state[16],
                                     uint8_t out_rx_crsf22_frame[CrsfConst::kRcFrame22WireSize]) {
    const uint16_t expected_crc = calcElrsOtaCrc16(reinterpret_cast<const uint8_t*>(&ota8), 11u);
    const uint16_t rx_crc = static_cast<uint16_t>(static_cast<uint16_t>(ota8.crc16_le[0]) |
                                                  (static_cast<uint16_t>(ota8.crc16_le[1]) << 8));
    if (rx_crc != expected_crc) {
        return false;
    }

    const bool is_armed = (ota8.header & 0x01u) != 0u;
    const bool is_high_aux = (ota8.header & 0x02u) != 0u;

    unpackOta4x10ToUInt11(ota8.ch_low, &rx_channel_state[0]);
    unpackOta4x10ToUInt11(ota8.ch_high, is_high_aux ? &rx_channel_state[8] : &rx_channel_state[4]);
    rx_channel_state[13] = is_armed ? CrsfConst::kChannelVal2000 : CrsfConst::kChannelVal1000;

    out_rx_crsf22_frame[0] = CrsfConst::kAddrFlightController;
    out_rx_crsf22_frame[1] = 24u;
    out_rx_crsf22_frame[2] = CrsfConst::kFrameRcChannelsPacked;
    packCrsf16Channels(rx_channel_state, &out_rx_crsf22_frame[3]);
    out_rx_crsf22_frame[25] = crc8DvbS2(&out_rx_crsf22_frame[2], 23u);
    return true;
}

// ---------------------------------------------------------------------------
// 2. Byte-by-Byte CRSF Stream Parser & 0x14 LINK_STATISTICS
// ---------------------------------------------------------------------------

void CrsfStreamParser::reset() {
    len_ = 0;
    valid_frames_ = 0;
    crc_errors_ = 0;
    framing_resyncs_ = 0;
}

void CrsfStreamParser::shiftLeft(size_t n) {
    if (n >= len_) {
        len_ = 0;
        return;
    }
    std::memmove(buf_, buf_ + n, len_ - n);
    len_ -= n;
}

void CrsfStreamParser::discardLeadingNonSync() {
    size_t idx = 0;
    while (idx < len_ && !isValidCrsfSyncByte(buf_[idx])) {
        ++idx;
    }
    if (idx > 0) {
        shiftLeft(idx);
    }
}

bool CrsfStreamParser::tryExtractFrame(CrsfFrameView* out_frame) {
    while (len_ > 0) {
        discardLeadingNonSync();
        if (len_ < 2u) {
            return false;
        }

        const uint8_t frame_len = buf_[1];
        if (frame_len < CrsfConst::kMinLengthField || frame_len > CrsfConst::kMaxLengthField) {
            ++framing_resyncs_;
            shiftLeft(1u);
            continue;
        }

        const size_t total_wire_len = static_cast<size_t>(frame_len) + 2u;
        if (len_ < total_wire_len) {
            return false;  // Wait for remaining bytes
        }

        const uint8_t expected_crc = crc8DvbS2(&buf_[2], static_cast<size_t>(frame_len - 1u));
        const uint8_t actual_crc = buf_[total_wire_len - 1u];
        if (actual_crc != expected_crc) {
            ++crc_errors_;
            ++framing_resyncs_;
            // Slide by 1 byte instead of discarding the whole buffer so a valid frame
            // immediately following noise is still recovered cleanly!
            shiftLeft(1u);
            continue;
        }

        std::memcpy(latched_, buf_, total_wire_len);
        shiftLeft(total_wire_len);
        ++valid_frames_;

        if (out_frame != nullptr) {
            out_frame->sync_byte = latched_[0];
            out_frame->length = latched_[1];
            out_frame->type = latched_[2];
            out_frame->payload_len = static_cast<size_t>(frame_len - 2u);
            out_frame->payload = (out_frame->payload_len > 0u) ? &latched_[3] : nullptr;
            out_frame->crc = latched_[total_wire_len - 1u];
        }
        return true;
    }
    return false;
}

bool CrsfStreamParser::feedByte(uint8_t byte, CrsfFrameView* out_frame) {
    if (len_ == 0u && !isValidCrsfSyncByte(byte)) {
        ++framing_resyncs_;
        return false;
    }
    if (len_ >= sizeof(buf_)) {
        ++framing_resyncs_;
        shiftLeft(1u);
        discardLeadingNonSync();
    }
    buf_[len_++] = byte;
    return tryExtractFrame(out_frame);
}

bool CrsfStreamParser::pollFrame(CrsfFrameView* out_frame) {
    return tryExtractFrame(out_frame);
}

bool CrsfStreamParser::resyncStalledFrame(CrsfFrameView* out_frame) {
    if (len_ == 0u) {
        return false;
    }
    ++framing_resyncs_;
    shiftLeft(1u);
    discardLeadingNonSync();
    return tryExtractFrame(out_frame);
}

size_t encodeCrsfLinkStatisticsFrame(const CrsfLinkStatistics& stats,
                                     uint8_t out_frame[14],
                                     uint8_t sync_byte) {
    out_frame[0] = sync_byte;
    out_frame[1] = 12u;  // 1 (type) + 10 (payload) + 1 (crc)
    out_frame[2] = CrsfConst::kFrameLinkStatistics;
    out_frame[3] = stats.uplink_rssi_1_neg_dbm;
    out_frame[4] = stats.uplink_rssi_2_neg_dbm;
    out_frame[5] = stats.uplink_lq_pct;
    out_frame[6] = static_cast<uint8_t>(stats.uplink_snr_db);
    out_frame[7] = stats.active_antenna;
    out_frame[8] = stats.rf_mode;
    out_frame[9] = stats.uplink_tx_power_enum;
    out_frame[10] = stats.downlink_rssi_neg_dbm;
    out_frame[11] = stats.downlink_lq_pct;
    out_frame[12] = static_cast<uint8_t>(stats.downlink_snr_db);
    out_frame[13] = crc8DvbS2(&out_frame[2], 11u);
    return 14u;
}

bool decodeCrsfLinkStatisticsPayload(const uint8_t* payload,
                                     size_t payload_len,
                                     CrsfLinkStatistics* out_stats) {
    if (payload == nullptr || out_stats == nullptr || payload_len < 10u) {
        return false;
    }
    out_stats->uplink_rssi_1_neg_dbm = payload[0];
    out_stats->uplink_rssi_2_neg_dbm = payload[1];
    out_stats->uplink_lq_pct = std::min<uint8_t>(payload[2], 100u);
    out_stats->uplink_snr_db = static_cast<int8_t>(payload[3]);
    out_stats->active_antenna = payload[4];
    out_stats->rf_mode = payload[5];
    out_stats->uplink_tx_power_enum = payload[6];
    out_stats->downlink_rssi_neg_dbm = payload[7];
    out_stats->downlink_lq_pct = std::min<uint8_t>(payload[8], 100u);
    out_stats->downlink_snr_db = static_cast<int8_t>(payload[9]);
    return true;
}

void applyLinkStatisticsToHealth(BoardRole role,
                                 const CrsfLinkStatistics& stats,
                                 bool* out_rf_linked,
                                 uint8_t* out_rf_lq_pct,
                                 int8_t* out_rf_rssi_dbm) {
    uint8_t lq = stats.uplink_lq_pct;
    uint8_t neg_rssi = (stats.active_antenna == 1u && stats.uplink_rssi_2_neg_dbm != 0u)
                           ? stats.uplink_rssi_2_neg_dbm
                           : stats.uplink_rssi_1_neg_dbm;

    if (role == BoardRole::Lite) {
        if (lq == 0u && stats.downlink_lq_pct > 0u) {
            lq = stats.downlink_lq_pct;
        }
        if (neg_rssi == 0u && stats.downlink_rssi_neg_dbm != 0u) {
            neg_rssi = stats.downlink_rssi_neg_dbm;
        }
    }

    const bool linked = (lq > 0u);
    if (out_rf_linked != nullptr) {
        *out_rf_linked = linked;
    }
    if (out_rf_lq_pct != nullptr) {
        *out_rf_lq_pct = linked ? lq : 0u;
    }
    if (out_rf_rssi_dbm != nullptr) {
        *out_rf_rssi_dbm = linked ? negU8RssiToDbm(neg_rssi) : static_cast<int8_t>(-120);
    }
}

// ---------------------------------------------------------------------------
// 3. Downlink CRSF 0x80 (0xF2, 0x5200..0x520F), 0x08, & 0x21 Telemetry
// ---------------------------------------------------------------------------

uint32_t packTelemetrySlot0x5200(const DroidTelemetryState& st) {
    return (static_cast<uint32_t>(st.online_boards_mask) & 0xFFFFu) |
           (static_cast<uint32_t>(st.status_flags) << 16) |
           (static_cast<uint32_t>(st.proto_ver & 0x0Fu) << 24) |
           (static_cast<uint32_t>(st.frame_seq & 0x0Fu) << 28);
}

uint32_t packTelemetrySlot0x5201(const DroidTelemetryState& st) {
    return (static_cast<uint32_t>(st.battery_left.pack10Bit()) & 0x3FFu) |
           ((static_cast<uint32_t>(st.battery_right.pack10Bit()) & 0x3FFu) << 10) |
           ((static_cast<uint32_t>(st.battery_dome.pack10Bit()) & 0x3FFu) << 20);
}

uint32_t packTelemetrySlot0x5202(const DroidTelemetryState& st) {
    return static_cast<uint32_t>(st.battery_left.millivolts) |
           (static_cast<uint32_t>(st.battery_right.millivolts) << 16);
}

uint32_t packTelemetrySlot0x5203(const DroidTelemetryState& st) {
    return static_cast<uint32_t>(st.battery_dome.millivolts) |
           (static_cast<uint32_t>(st.rx_vin_mv) << 16);
}

uint32_t packTelemetrySlot0x5204(const DroidTelemetryState& st) {
    return (st.sound_playing ? 1u : 0u) |
           (static_cast<uint32_t>(st.sound_seq & 0x7Fu) << 1) |
           (static_cast<uint32_t>(st.sound_bank) << 8) |
           (static_cast<uint32_t>(st.sound_track) << 16);
}

uint32_t packTelemetrySlot0x5205(const DroidTelemetryState& st) {
    return static_cast<uint32_t>(st.active_effect_id) |
           (static_cast<uint32_t>(st.fx_seq) << 8) |
           (static_cast<uint32_t>(static_cast<uint8_t>(st.rumble_cmd)) << 16) |
           (static_cast<uint32_t>(st.rumble_seq) << 24);
}

size_t encodeCrsfArdupilot0x80Frame(const TelemetryKvSlot* slots,
                                    size_t count,
                                    uint8_t out_frame[CrsfConst::kMaxFrameSize],
                                    uint8_t sync_byte) {
    if (slots == nullptr || out_frame == nullptr ||
        count < CrsfConst::kMinTelemetrySlots || count > CrsfConst::kMaxTelemetrySlots) {
        return 0u;
    }

    const uint8_t frame_len = static_cast<uint8_t>(1u + 2u + 6u * count + 1u);
    out_frame[0] = sync_byte;
    out_frame[1] = frame_len;
    out_frame[2] = CrsfConst::kFrameArdupilotResp;
    out_frame[3] = CrsfConst::kArdupilotSubTypeMulti;  // 0xF2
    out_frame[4] = static_cast<uint8_t>(count);        // Strictly 0x01..0x09

    for (size_t i = 0; i < count; ++i) {
        const size_t off = 5u + 6u * i;
        const uint16_t appid = slots[i].appid;
        const uint32_t val = slots[i].value;
        out_frame[off + 0] = static_cast<uint8_t>(appid & 0xFFu);
        out_frame[off + 1] = static_cast<uint8_t>((appid >> 8) & 0xFFu);
        out_frame[off + 2] = static_cast<uint8_t>(val & 0xFFu);
        out_frame[off + 3] = static_cast<uint8_t>((val >> 8) & 0xFFu);
        out_frame[off + 4] = static_cast<uint8_t>((val >> 16) & 0xFFu);
        out_frame[off + 5] = static_cast<uint8_t>((val >> 24) & 0xFFu);
    }

    const size_t crc_pos = 5u + 6u * count;
    out_frame[crc_pos] = crc8DvbS2(&out_frame[2], 3u + 6u * count);
    return crc_pos + 1u;
}

bool decodeCrsfArdupilot0x80Payload(const uint8_t* payload,
                                    size_t payload_len,
                                    TelemetryKvSlot out_slots[CrsfConst::kMaxTelemetrySlots],
                                    size_t* out_count) {
    if (payload == nullptr || out_slots == nullptr || out_count == nullptr || payload_len < 8u) {
        return false;
    }
    if (payload[0] != CrsfConst::kArdupilotSubTypeMulti) {
        return false;
    }
    const uint8_t count = payload[1];
    if (count < CrsfConst::kMinTelemetrySlots || count > CrsfConst::kMaxTelemetrySlots) {
        return false;
    }
    if (payload_len != static_cast<size_t>(2u + 6u * count)) {
        return false;
    }

    for (size_t i = 0; i < count; ++i) {
        const size_t off = 2u + 6u * i;
        out_slots[i].appid = static_cast<uint16_t>(
            static_cast<uint16_t>(payload[off]) |
            (static_cast<uint16_t>(payload[off + 1]) << 8));
        out_slots[i].value =
            static_cast<uint32_t>(payload[off + 2]) |
            (static_cast<uint32_t>(payload[off + 3]) << 8) |
            (static_cast<uint32_t>(payload[off + 4]) << 16) |
            (static_cast<uint32_t>(payload[off + 5]) << 24);
    }
    *out_count = count;
    return true;
}

size_t applyTelemetry0x80Slots(const TelemetryKvSlot* slots,
                               size_t count,
                               uint32_t now_ms,
                               DroidTelemetryState* state) {
    if (slots == nullptr || state == nullptr || count == 0u) {
        return 0u;
    }

    size_t applied = 0;
    for (size_t i = 0; i < count; ++i) {
        const uint16_t appid = slots[i].appid;
        const uint32_t val = slots[i].value;

        switch (appid) {
            case TelemetryAppId::kSystemAndCanHealth:
                state->online_boards_mask = static_cast<uint16_t>(val & 0xFFFFu);
                state->status_flags = static_cast<uint8_t>((val >> 16) & 0xFFu);
                state->proto_ver = static_cast<uint8_t>((val >> 24) & 0x0Fu);
                state->frame_seq = static_cast<uint8_t>((val >> 28) & 0x0Fu);
                ++applied;
                break;

            case TelemetryAppId::kBatteryLevelsFlags:
                state->battery_left = BatteryPackTelemetry::unpack10Bit(
                    static_cast<uint16_t>(val & 0x3FFu), state->battery_left.millivolts);
                state->battery_right = BatteryPackTelemetry::unpack10Bit(
                    static_cast<uint16_t>((val >> 10) & 0x3FFu), state->battery_right.millivolts);
                state->battery_dome = BatteryPackTelemetry::unpack10Bit(
                    static_cast<uint16_t>((val >> 20) & 0x3FFu), state->battery_dome.millivolts);
                ++applied;
                break;

            case TelemetryAppId::kBatteryVoltagesLR:
                state->battery_left.millivolts = static_cast<uint16_t>(val & 0xFFFFu);
                state->battery_right.millivolts = static_cast<uint16_t>((val >> 16) & 0xFFFFu);
                ++applied;
                break;

            case TelemetryAppId::kBatteryVoltDomeRx:
                state->battery_dome.millivolts = static_cast<uint16_t>(val & 0xFFFFu);
                state->rx_vin_mv = static_cast<uint16_t>((val >> 16) & 0xFFFFu);
                ++applied;
                break;

            case TelemetryAppId::kActiveSound:
                state->sound_playing = (val & 0x01u) != 0u;
                state->sound_seq = static_cast<uint8_t>((val >> 1) & 0x7Fu);
                state->sound_bank = static_cast<uint8_t>((val >> 8) & 0xFFu);
                state->sound_track = static_cast<uint16_t>((val >> 16) & 0xFFFFu);
                ++applied;
                break;

            case TelemetryAppId::kActiveFxAndNotify: {
                state->active_effect_id = static_cast<uint8_t>(val & 0xFFu);
                state->fx_seq = static_cast<uint8_t>((val >> 8) & 0xFFu);
                const uint8_t rcmd = static_cast<uint8_t>((val >> 16) & 0xFFu);
                state->rumble_cmd = (rcmd <= 4u)
                                        ? static_cast<RumbleNotifyPattern>(rcmd)
                                        : RumbleNotifyPattern::None;
                state->rumble_seq = static_cast<uint8_t>((val >> 24) & 0xFFu);
                ++applied;
                break;
            }

            case TelemetryAppId::kCustom0:
                state->custom_0 = val;
                ++applied;
                break;

            case TelemetryAppId::kCustom1:
                state->custom_1 = val;
                ++applied;
                break;

            default:
                break;
        }
    }

    if (applied > 0u) {
        state->last_update_ms = now_ms;
    }
    return applied;
}

size_t encodeCrsfBatterySensorFrame(const CrsfBatterySensor& bat,
                                    uint8_t out_frame[12],
                                    uint8_t sync_byte) {
    out_frame[0] = sync_byte;
    out_frame[1] = 10u;  // 1 (type) + 8 (payload) + 1 (crc)
    out_frame[2] = CrsfConst::kFrameBatterySensor;
    // Big-endian uint16 0.1V
    out_frame[3] = static_cast<uint8_t>((bat.voltage_dv >> 8) & 0xFFu);
    out_frame[4] = static_cast<uint8_t>(bat.voltage_dv & 0xFFu);
    // Big-endian uint16 0.1A
    out_frame[5] = static_cast<uint8_t>((bat.current_da >> 8) & 0xFFu);
    out_frame[6] = static_cast<uint8_t>(bat.current_da & 0xFFu);
    // Big-endian 24-bit mAh
    out_frame[7] = static_cast<uint8_t>((bat.capacity_mah >> 16) & 0xFFu);
    out_frame[8] = static_cast<uint8_t>((bat.capacity_mah >> 8) & 0xFFu);
    out_frame[9] = static_cast<uint8_t>(bat.capacity_mah & 0xFFu);
    // Remaining %
    out_frame[10] = std::min<uint8_t>(bat.remaining_pct, 100u);
    out_frame[11] = crc8DvbS2(&out_frame[2], 9u);
    return 12u;
}

size_t encodeDroidBatterySensorFrame(const DroidTelemetryState& st,
                                     uint8_t out_frame[12],
                                     uint8_t sync_byte) {
    uint16_t primary_mv = 0u;
    if (st.battery_left.millivolts > 0u && st.battery_right.millivolts > 0u) {
        primary_mv = std::min(st.battery_left.millivolts, st.battery_right.millivolts);
    } else if (st.battery_left.millivolts > 0u) {
        primary_mv = st.battery_left.millivolts;
    } else if (st.battery_right.millivolts > 0u) {
        primary_mv = st.battery_right.millivolts;
    } else if (st.battery_dome.millivolts > 0u) {
        primary_mv = st.battery_dome.millivolts;
    } else {
        primary_mv = st.rx_vin_mv;
    }

    uint8_t min_pct = 127u;
    const uint8_t p_left = packLevelToPctEstimate(st.battery_left);
    const uint8_t p_right = packLevelToPctEstimate(st.battery_right);
    const uint8_t p_dome = packLevelToPctEstimate(st.battery_dome);
    if (p_left <= 100u) min_pct = std::min(min_pct, p_left);
    if (p_right <= 100u) min_pct = std::min(min_pct, p_right);
    if (p_dome <= 100u) min_pct = std::min(min_pct, p_dome);

    CrsfBatterySensor bat{};
    bat.voltage_dv = static_cast<uint16_t>((static_cast<uint32_t>(primary_mv) + 50u) / 100u);
    bat.current_da = 0u;
    bat.capacity_mah = 0u;
    bat.remaining_pct = (min_pct <= 100u) ? min_pct : 0u;
    return encodeCrsfBatterySensorFrame(bat, out_frame, sync_byte);
}

bool decodeCrsfBatterySensorPayload(const uint8_t* payload,
                                    size_t payload_len,
                                    CrsfBatterySensor* out_bat) {
    if (payload == nullptr || out_bat == nullptr || payload_len < 8u) {
        return false;
    }
    out_bat->voltage_dv = static_cast<uint16_t>(
        (static_cast<uint16_t>(payload[0]) << 8) | static_cast<uint16_t>(payload[1]));
    out_bat->current_da = static_cast<uint16_t>(
        (static_cast<uint16_t>(payload[2]) << 8) | static_cast<uint16_t>(payload[3]));
    out_bat->capacity_mah =
        (static_cast<uint32_t>(payload[4]) << 16) |
        (static_cast<uint32_t>(payload[5]) << 8) |
        static_cast<uint32_t>(payload[6]);
    out_bat->remaining_pct = std::min<uint8_t>(payload[7], 100u);
    return true;
}

void formatEffectiveFlightModeLabel(const DroidTelemetryState& st,
                                    bool rx_failsafe,
                                    bool rx_armed,
                                    char out_label[17]) {
    if (st.flight_mode_label[0] != '\0') {
        size_t i = 0;
        while (i < 16u && st.flight_mode_label[i] != '\0') {
            out_label[i] = st.flight_mode_label[i];
            ++i;
        }
        out_label[i] = '\0';
        return;
    }

    const bool droid_fs = (st.status_flags & 0x02u) != 0u;
    const bool droid_armed = (st.status_flags & 0x01u) != 0u;
    if (rx_failsafe || droid_fs) {
        std::snprintf(out_label, 17, "%s", "FAILSAFE");
    } else if (rx_armed || droid_armed) {
        if (st.active_effect_id != 0u) {
            std::snprintf(out_label, 17, "ARMED FX#%u", static_cast<unsigned>(st.active_effect_id));
        } else {
            std::snprintf(out_label, 17, "%s", "ARMED");
        }
    } else {
        std::snprintf(out_label, 17, "%s", "DISARMED");
    }
}

size_t encodeCrsfFlightModeFrame(const char* label,
                                 uint8_t out_frame[22],
                                 uint8_t sync_byte) {
    const char* src = (label != nullptr && label[0] != '\0') ? label : "DISARMED";
    size_t text_len = 0;
    while (text_len < 16u && src[text_len] != '\0') {
        ++text_len;
    }

    const size_t payload_len = text_len + 1u;  // Include NUL terminator
    out_frame[0] = sync_byte;
    out_frame[1] = static_cast<uint8_t>(1u + payload_len + 1u);
    out_frame[2] = CrsfConst::kFrameFlightMode;
    std::memcpy(&out_frame[3], src, text_len);
    out_frame[3 + text_len] = '\0';
    out_frame[3 + payload_len] = crc8DvbS2(&out_frame[2], 1u + payload_len);
    return 4u + payload_len;
}

bool decodeCrsfFlightModePayload(const uint8_t* payload,
                                 size_t payload_len,
                                 char out_label[17]) {
    if (payload == nullptr || out_label == nullptr || payload_len == 0u) {
        return false;
    }
    const size_t cap = std::min<size_t>(payload_len, 16u);
    size_t i = 0;
    while (i < cap && payload[i] != '\0') {
        const uint8_t c = payload[i];
        out_label[i] = (c >= 0x20u && c <= 0x7Eu) ? static_cast<char>(c) : '?';
        ++i;
    }
    out_label[i] = '\0';
    return true;
}

void RxTelemetryScheduler::reset() {
    current_ = DroidTelemetryState{};
    baseline_ = DroidTelemetryState{};
    has_baseline_ = false;
    dirty_mask_ = 0;
    custom_explicit_dirty_ = 0;
    tx_frame_seq_ = 0;
    sent_initial_0x80_ = false;
    last_0x80_ms_ = 0;
    last_full_0x80_ms_ = 0;
    sent_initial_0x08_ = false;
    last_0x08_ms_ = 0;
    sent_initial_0x21_ = false;
    last_0x21_ms_ = 0;
    std::memset(last_0x21_label_, 0, sizeof(last_0x21_label_));
}

void RxTelemetryScheduler::markCustomSlotDirty(bool custom0, bool custom1) {
    if (custom0) {
        dirty_mask_ |= kDirty0x520E;
        custom_explicit_dirty_ |= kDirty0x520E;
    }
    if (custom1) {
        dirty_mask_ |= kDirty0x520F;
        custom_explicit_dirty_ |= kDirty0x520F;
    }
}

void RxTelemetryScheduler::updateState(const DroidTelemetryState& next_state) {
    if (!has_baseline_) {
        current_ = next_state;
        baseline_ = next_state;
        has_baseline_ = true;
        return;
    }

    // Compare each slot against last emitted baseline so rapid multiple updates within a
    // 200 ms rate-limit window accumulate cleanly without losing rumble_seq / alarm changes!
    if ((packTelemetrySlot0x5200(next_state) & 0x0FFFFFFFu) !=
        (packTelemetrySlot0x5200(baseline_) & 0x0FFFFFFFu)) {
        dirty_mask_ |= kDirty0x5200;
    }
    if (packTelemetrySlot0x5201(next_state) != packTelemetrySlot0x5201(baseline_)) {
        dirty_mask_ |= kDirty0x5201;
    }
    const uint32_t next_5202 = packTelemetrySlot0x5202(next_state);
    if (next_5202 != 0u && next_5202 != packTelemetrySlot0x5202(baseline_)) {
        dirty_mask_ |= kDirty0x5202;
    }
    const uint32_t next_5203 = packTelemetrySlot0x5203(next_state);
    if (next_5203 != 0u && next_5203 != packTelemetrySlot0x5203(baseline_)) {
        dirty_mask_ |= kDirty0x5203;
    }
    if (packTelemetrySlot0x5204(next_state) != packTelemetrySlot0x5204(baseline_)) {
        dirty_mask_ |= kDirty0x5204;
    }
    if (packTelemetrySlot0x5205(next_state) != packTelemetrySlot0x5205(baseline_)) {
        dirty_mask_ |= kDirty0x5205;
    }
    if (next_state.custom_0 != baseline_.custom_0) {
        dirty_mask_ |= kDirty0x520E;
        custom_explicit_dirty_ |= kDirty0x520E;
    }
    if (next_state.custom_1 != baseline_.custom_1) {
        dirty_mask_ |= kDirty0x520F;
        custom_explicit_dirty_ |= kDirty0x520F;
    }

    current_ = next_state;
}

size_t RxTelemetryScheduler::buildFull0x80(uint8_t out_frame[CrsfConst::kMaxFrameSize]) {
    TelemetryKvSlot slots[CrsfConst::kMaxTelemetrySlots] = {};
    size_t count = 0;

    current_.frame_seq = static_cast<uint8_t>(tx_frame_seq_ & 0x0Fu);
    tx_frame_seq_ = static_cast<uint8_t>((tx_frame_seq_ + 1u) & 0x0Fu);

    slots[count++] = {TelemetryAppId::kSystemAndCanHealth, packTelemetrySlot0x5200(current_)};
    slots[count++] = {TelemetryAppId::kBatteryLevelsFlags, packTelemetrySlot0x5201(current_)};

    // ADR 0005: Omit 0x5202 and 0x5203 when both voltages in the pair are 0
    const uint32_t v5202 = packTelemetrySlot0x5202(current_);
    if (v5202 != 0u) {
        slots[count++] = {TelemetryAppId::kBatteryVoltagesLR, v5202};
    }
    const uint32_t v5203 = packTelemetrySlot0x5203(current_);
    if (v5203 != 0u) {
        slots[count++] = {TelemetryAppId::kBatteryVoltDomeRx, v5203};
    }

    slots[count++] = {TelemetryAppId::kActiveSound, packTelemetrySlot0x5204(current_)};
    slots[count++] = {TelemetryAppId::kActiveFxAndNotify, packTelemetrySlot0x5205(current_)};

    if (current_.custom_0 != 0u || (custom_explicit_dirty_ & kDirty0x520E) != 0u) {
        slots[count++] = {TelemetryAppId::kCustom0, current_.custom_0};
    }
    if (current_.custom_1 != 0u || (custom_explicit_dirty_ & kDirty0x520F) != 0u) {
        slots[count++] = {TelemetryAppId::kCustom1, current_.custom_1};
    }

    baseline_ = current_;
    has_baseline_ = true;
    dirty_mask_ = 0;
    custom_explicit_dirty_ = 0;
    return encodeCrsfArdupilot0x80Frame(slots, count, out_frame);
}

size_t RxTelemetryScheduler::buildDirty0x80(uint8_t out_frame[CrsfConst::kMaxFrameSize]) {
    TelemetryKvSlot slots[CrsfConst::kMaxTelemetrySlots] = {};
    size_t count = 0;

    if ((dirty_mask_ & kDirty0x5200) != 0u) {
        current_.frame_seq = static_cast<uint8_t>(tx_frame_seq_ & 0x0Fu);
        tx_frame_seq_ = static_cast<uint8_t>((tx_frame_seq_ + 1u) & 0x0Fu);
        slots[count++] = {TelemetryAppId::kSystemAndCanHealth, packTelemetrySlot0x5200(current_)};
        baseline_.online_boards_mask = current_.online_boards_mask;
        baseline_.status_flags = current_.status_flags;
        baseline_.proto_ver = current_.proto_ver;
        baseline_.frame_seq = current_.frame_seq;
    }
    if ((dirty_mask_ & kDirty0x5201) != 0u) {
        slots[count++] = {TelemetryAppId::kBatteryLevelsFlags, packTelemetrySlot0x5201(current_)};
        baseline_.battery_left.present = current_.battery_left.present;
        baseline_.battery_left.level = current_.battery_left.level;
        baseline_.battery_left.pct = current_.battery_left.pct;
        baseline_.battery_right.present = current_.battery_right.present;
        baseline_.battery_right.level = current_.battery_right.level;
        baseline_.battery_right.pct = current_.battery_right.pct;
        baseline_.battery_dome.present = current_.battery_dome.present;
        baseline_.battery_dome.level = current_.battery_dome.level;
        baseline_.battery_dome.pct = current_.battery_dome.pct;
    }
    if ((dirty_mask_ & kDirty0x5202) != 0u) {
        const uint32_t v5202 = packTelemetrySlot0x5202(current_);
        if (v5202 != 0u) {
            slots[count++] = {TelemetryAppId::kBatteryVoltagesLR, v5202};
        }
        baseline_.battery_left.millivolts = current_.battery_left.millivolts;
        baseline_.battery_right.millivolts = current_.battery_right.millivolts;
    }
    if ((dirty_mask_ & kDirty0x5203) != 0u) {
        const uint32_t v5203 = packTelemetrySlot0x5203(current_);
        if (v5203 != 0u) {
            slots[count++] = {TelemetryAppId::kBatteryVoltDomeRx, v5203};
        }
        baseline_.battery_dome.millivolts = current_.battery_dome.millivolts;
        baseline_.rx_vin_mv = current_.rx_vin_mv;
    }
    if ((dirty_mask_ & kDirty0x5204) != 0u) {
        slots[count++] = {TelemetryAppId::kActiveSound, packTelemetrySlot0x5204(current_)};
        baseline_.sound_playing = current_.sound_playing;
        baseline_.sound_seq = current_.sound_seq;
        baseline_.sound_bank = current_.sound_bank;
        baseline_.sound_track = current_.sound_track;
    }
    if ((dirty_mask_ & kDirty0x5205) != 0u) {
        slots[count++] = {TelemetryAppId::kActiveFxAndNotify, packTelemetrySlot0x5205(current_)};
        baseline_.active_effect_id = current_.active_effect_id;
        baseline_.fx_seq = current_.fx_seq;
        baseline_.rumble_cmd = current_.rumble_cmd;
        baseline_.rumble_seq = current_.rumble_seq;
    }
    if ((dirty_mask_ & kDirty0x520E) != 0u) {
        if (current_.custom_0 != 0u || (custom_explicit_dirty_ & kDirty0x520E) != 0u) {
            slots[count++] = {TelemetryAppId::kCustom0, current_.custom_0};
        }
        baseline_.custom_0 = current_.custom_0;
    }
    if ((dirty_mask_ & kDirty0x520F) != 0u) {
        if (current_.custom_1 != 0u || (custom_explicit_dirty_ & kDirty0x520F) != 0u) {
            slots[count++] = {TelemetryAppId::kCustom1, current_.custom_1};
        }
        baseline_.custom_1 = current_.custom_1;
    }

    has_baseline_ = true;
    dirty_mask_ = 0;
    custom_explicit_dirty_ = 0;
    if (count == 0u) {
        return 0u;
    }
    return encodeCrsfArdupilot0x80Frame(slots, count, out_frame);
}

size_t RxTelemetryScheduler::pollNextFrame(uint32_t now_ms,
                                           bool rx_failsafe,
                                           bool rx_armed,
                                           uint8_t out_frame[CrsfConst::kMaxFrameSize]) {
    if (out_frame == nullptr) {
        return 0u;
    }

    // 1. Primary 0x80 (0xF2) structured Droid Telemetry (dirty-slot <= 5 Hz + 1 Hz full refresh)
    const bool cooldown_elapsed =
        !sent_initial_0x80_ ||
        (static_cast<uint32_t>(now_ms - last_0x80_ms_) >= CrsfConst::kTelemetryDirtyMinMs);
    const bool full_due =
        !sent_initial_0x80_ ||
        (static_cast<uint32_t>(now_ms - last_full_0x80_ms_) >= CrsfConst::kTelemetryRefreshMs);

    if (cooldown_elapsed && full_due) {
        const size_t n = buildFull0x80(out_frame);
        if (n > 0u) {
            sent_initial_0x80_ = true;
            last_0x80_ms_ = now_ms;
            last_full_0x80_ms_ = now_ms;
            return n;
        }
    } else if (cooldown_elapsed && dirty_mask_ != 0u) {
        const size_t n = buildDirty0x80(out_frame);
        if (n > 0u) {
            sent_initial_0x80_ = true;
            last_0x80_ms_ = now_ms;
            return n;
        }
    }

    // 2. Companion 0x21 FLIGHT_MODE (on change >= 200 ms + 1 Hz refresh)
    char eff_label[17] = {};
    formatEffectiveFlightModeLabel(current_, rx_failsafe, rx_armed, eff_label);
    const bool label_changed = std::strcmp(eff_label, last_0x21_label_) != 0;
    const bool fm_change_due =
        label_changed &&
        (!sent_initial_0x21_ ||
         static_cast<uint32_t>(now_ms - last_0x21_ms_) >= CrsfConst::kFlightModeChangeMinMs);
    const bool fm_periodic_due =
        !sent_initial_0x21_ ||
        (static_cast<uint32_t>(now_ms - last_0x21_ms_) >= CrsfConst::kCompanionRefreshMs);

    if (fm_change_due || fm_periodic_due) {
        const size_t n = encodeCrsfFlightModeFrame(eff_label, out_frame);
        std::memcpy(last_0x21_label_, eff_label, sizeof(last_0x21_label_));
        sent_initial_0x21_ = true;
        last_0x21_ms_ = now_ms;
        return n;
    }

    // 3. Companion 0x08 BATTERY_SENSOR (1 Hz refresh)
    if (!sent_initial_0x08_ ||
        static_cast<uint32_t>(now_ms - last_0x08_ms_) >= CrsfConst::kCompanionRefreshMs) {
        const size_t n = encodeDroidBatterySensorFrame(current_, out_frame);
        sent_initial_0x08_ = true;
        last_0x08_ms_ = now_ms;
        return n;
    }

    return 0u;
}

// ---------------------------------------------------------------------------
// 4. Non-Blocking Boot-Time ExpressLRS v4 CRSF Parameter Configurator
// ---------------------------------------------------------------------------

size_t buildCrsfDevicePingFrame(uint8_t out_frame[6], uint8_t dest_addr, uint8_t orig_addr) {
    out_frame[0] = dest_addr;
    out_frame[1] = 0x04u;
    out_frame[2] = CrsfConst::kFrameDevicePing;
    out_frame[3] = dest_addr;
    out_frame[4] = orig_addr;
    out_frame[5] = crc8DvbS2(&out_frame[2], 3u);
    return 6u;
}

size_t buildCrsfParamReadFrame(uint8_t out_frame[8],
                               uint8_t dest_addr,
                               uint8_t field_id,
                               uint8_t chunk_idx,
                               uint8_t orig_addr) {
    out_frame[0] = dest_addr;
    out_frame[1] = 0x06u;
    out_frame[2] = CrsfConst::kFrameParamRead;
    out_frame[3] = dest_addr;
    out_frame[4] = orig_addr;
    out_frame[5] = field_id;
    out_frame[6] = chunk_idx;
    out_frame[7] = crc8DvbS2(&out_frame[2], 5u);
    return 8u;
}

size_t buildCrsfParamWriteFrame(uint8_t out_frame[8],
                                uint8_t dest_addr,
                                uint8_t field_id,
                                uint8_t value,
                                uint8_t orig_addr) {
    out_frame[0] = dest_addr;
    out_frame[1] = 0x06u;
    out_frame[2] = CrsfConst::kFrameParamWrite;
    out_frame[3] = dest_addr;
    out_frame[4] = orig_addr;
    out_frame[5] = field_id;
    out_frame[6] = value;
    out_frame[7] = crc8DvbS2(&out_frame[2], 5u);
    return 8u;
}

void ElrsParamConfigurator::start(BoardRole role, const R2MoteConfig& cfg, uint32_t now_ms) {
    role_ = role;
    cfg_ = cfg;
    target_addr_ = (role == BoardRole::Rx) ? CrsfConst::kAddrReceiver : CrsfConst::kAddrTransmitter;
    orig_addr_ = (role == BoardRole::Rx) ? CrsfConst::kAddrFlightController
                                         : CrsfConst::kAddrRadioTransmitter;

    state_ = ElrsParamConfigState::Pinging;
    module_detected_ = false;
    std::memset(device_name_, 0, sizeof(device_name_));
    software_ver_ = 0;
    field_count_ = 0;
    attempt_count_ = 0;
    tx_pending_ = true;
    last_req_ms_ = now_ms;
    settle_start_ms_ = now_ms;
    cur_field_id_ = 1u;
    cur_chunk_idx_ = 0u;
    reass_len_ = 0u;
    need_second_pass_ = false;
    pass_num_ = 0u;
    wifi_field_id_ = 0u;
    writes_issued_ = 0u;
}

size_t ElrsParamConfigurator::buildTxWifiTriggerFrame(uint8_t out_frame[8]) const {
    const uint8_t fid = (wifi_field_id_ != 0u)
                            ? wifi_field_id_
                            : CrsfConst::kDefaultElrsTxWifiFieldId;
    return buildCrsfElrsTxWifiFrame(out_frame, fid, 0x01u);
}

size_t ElrsParamConfigurator::poll(uint32_t now_ms, uint8_t out_frame[CrsfConst::kMaxFrameSize]) {
    if (out_frame == nullptr) {
        return 0u;
    }

    if (state_ == ElrsParamConfigState::Pinging) {
        if (tx_pending_ ||
            static_cast<uint32_t>(now_ms - last_req_ms_) >= CrsfConst::kParamPingTimeoutMs) {
            if (!tx_pending_ && attempt_count_ >= CrsfConst::kParamMaxPingAttempts) {
                state_ = ElrsParamConfigState::ModuleAbsent;
                return 0u;
            }
            tx_pending_ = false;
            ++attempt_count_;
            last_req_ms_ = now_ms;
            return buildCrsfDevicePingFrame(out_frame, target_addr_, orig_addr_);
        }
        return 0u;
    }

    if (state_ == ElrsParamConfigState::SettlingPass) {
        if (static_cast<uint32_t>(now_ms - settle_start_ms_) >= CrsfConst::kParamPassSettleMs) {
            state_ = ElrsParamConfigState::ReadingParam;
            cur_field_id_ = 1u;
            cur_chunk_idx_ = 0u;
            reass_len_ = 0u;
            attempt_count_ = 0u;
            tx_pending_ = true;
        } else {
            return 0u;
        }
    }

    if (state_ == ElrsParamConfigState::ReadingParam) {
        if (tx_pending_) {
            if (static_cast<uint32_t>(now_ms - settle_start_ms_) < kParamWriteSettleMs) {
                return 0u;
            }
            tx_pending_ = false;
            attempt_count_ = 1u;
            last_req_ms_ = now_ms;
            return buildCrsfParamReadFrame(out_frame, target_addr_, cur_field_id_, cur_chunk_idx_, orig_addr_);
        }
        if (static_cast<uint32_t>(now_ms - last_req_ms_) >= CrsfConst::kParamReadTimeoutMs) {
            if (attempt_count_ >= CrsfConst::kParamMaxReadRetries) {
                // Skip unresponsive field without hanging boot
                advanceFieldOrFinish(now_ms);
                if (state_ == ElrsParamConfigState::ReadingParam && tx_pending_) {
                    tx_pending_ = false;
                    attempt_count_ = 1u;
                    last_req_ms_ = now_ms;
                    return buildCrsfParamReadFrame(out_frame, target_addr_, cur_field_id_, cur_chunk_idx_, orig_addr_);
                }
                return 0u;
            }
            ++attempt_count_;
            last_req_ms_ = now_ms;
            return buildCrsfParamReadFrame(out_frame, target_addr_, cur_field_id_, cur_chunk_idx_, orig_addr_);
        }
    }

    return 0u;
}

void ElrsParamConfigurator::advanceFieldOrFinish(uint32_t now_ms) {
    reass_len_ = 0u;
    cur_chunk_idx_ = 0u;
    attempt_count_ = 0u;

    if (cur_field_id_ < field_count_) {
        ++cur_field_id_;
        tx_pending_ = true;
        return;
    }

    if (need_second_pass_ && pass_num_ == 0u) {
        need_second_pass_ = false;
        pass_num_ = 1u;
        state_ = ElrsParamConfigState::SettlingPass;
        settle_start_ms_ = now_ms;
        tx_pending_ = false;
        return;
    }

    state_ = ElrsParamConfigState::Completed;
    tx_pending_ = false;
}

size_t ElrsParamConfigurator::handleReassembledParam(uint8_t field_id,
                                                     uint32_t now_ms,
                                                     uint8_t out_frame[CrsfConst::kMaxFrameSize]) {
    if (reass_len_ < 3u) {
        return 0u;
    }

    const uint8_t data_type = static_cast<uint8_t>(reass_buf_[1] & CrsfConst::kParamTypeMask);
    const char* name = reinterpret_cast<const char*>(&reass_buf_[2]);
    size_t pos = 2u;
    while (pos < reass_len_ && reass_buf_[pos] != '\0') {
        ++pos;
    }
    if (pos >= reass_len_) {
        return 0u;  // Missing NUL on name
    }
    ++pos;  // Advance past name NUL

    if (role_ == BoardRole::Lite && data_type == CrsfConst::kParamTypeCommand) {
        if (strContainsIgnoreCase(name, "WiFi") &&
            !strContainsIgnoreCase(name, "Rx") &&
            !strContainsIgnoreCase(name, "Backpack")) {
            wifi_field_id_ = field_id;
        }
        return 0u;
    }

    if (data_type != CrsfConst::kParamTypeTextSelection) {
        return 0u;
    }

    const char* options = reinterpret_cast<const char*>(&reass_buf_[pos]);
    while (pos < reass_len_ && reass_buf_[pos] != '\0') {
        ++pos;
    }
    if (pos + 1u >= reass_len_) {
        return 0u;  // Need at least current_value byte after options NUL
    }
    ++pos;  // Advance past options NUL
    const uint8_t current_val = reass_buf_[pos];
    int desired_idx = -1;

    if (role_ == BoardRole::Lite) {
        if (strEqualsIgnoreCase(name, "Packet Rate")) {
            desired_idx = findSelectionOption(options, [](const char* opt) {
                return strContainsIgnoreCase(opt, "333Hz Full");
            });
            if (desired_idx >= 0 && static_cast<uint8_t>(desired_idx) != current_val) {
                // Switching to 333Hz Full unlocks Full Res options on Switch Mode -> rescan once!
                need_second_pass_ = true;
            }
        } else if (strEqualsIgnoreCase(name, "Switch Mode")) {
            desired_idx = findSelectionOption(options, [](const char* opt) {
                return strContainsIgnoreCase(opt, "12ch Mixed");
            });
            if (desired_idx < 0 && pass_num_ == 0u) {
                // Packet Rate may appear after Switch Mode or still be settling
                need_second_pass_ = true;
            }
        } else if (strEqualsIgnoreCase(name, "Telem Ratio")) {
            const char* target_ratio = (cfg_.telem_ratio == 4u) ? "1:4" : "1:8";
            desired_idx = findSelectionOption(options, [&](const char* opt) {
                return optionStartsWithToken(opt, target_ratio);
            });
        } else if (strEqualsIgnoreCase(name, "Max Power") || strEqualsIgnoreCase(name, "TX Power")) {
            const uint16_t target_mw = cfg_.tx_pwr_mw;
            desired_idx = findSelectionOption(options, [&](const char* opt) {
                char* endp = nullptr;
                const long val = std::strtol(opt, &endp, 10);
                if (endp == opt) {
                    return false;
                }
                return val == static_cast<long>(target_mw);
            });
        } else if (strEqualsIgnoreCase(name, "Dynamic")) {
            desired_idx = findSelectionOption(options, [](const char* opt) {
                return optionStartsWithToken(opt, "Dyn") || optionStartsWithToken(opt, "On");
            });
        }
    } else {
        // BoardRole::Rx
        if (strEqualsIgnoreCase(name, "Failsafe Mode")) {
            desired_idx = findSelectionOption(options, [](const char* opt) {
                return strContainsIgnoreCase(opt, "No Pulse");
            });
        }
    }

    if (desired_idx >= 0 && static_cast<uint8_t>(desired_idx) != current_val) {
        ++writes_issued_;
        settle_start_ms_ = now_ms;
        return buildCrsfParamWriteFrame(out_frame, target_addr_, field_id,
                                        static_cast<uint8_t>(desired_idx), orig_addr_);
    }
    return 0u;
}

size_t ElrsParamConfigurator::onFrame(const CrsfFrameView& frame,
                                      uint32_t now_ms,
                                      uint8_t out_frame[CrsfConst::kMaxFrameSize]) {
    if (frame.payload == nullptr || frame.payload_len < 2u) {
        return 0u;
    }

    const uint8_t ext_orig = frame.payload[1];
    if (ext_orig != target_addr_) {
        return 0u;
    }

    // 1. 0x29 DEVICE_INFO: [dest, orig, device_name\0, serialNo(4), hwVer(4), swVer(4), fieldCnt(1), paramVer(1)]
    if (frame.type == CrsfConst::kFrameDeviceInfo) {
        size_t name_end = 2u;
        while (name_end < frame.payload_len && frame.payload[name_end] != '\0') {
            ++name_end;
        }
        if (name_end + 1u + 14u > frame.payload_len) {
            return 0u;
        }

        const size_t copy_n = std::min<size_t>(name_end - 2u, sizeof(device_name_) - 1u);
        std::memcpy(device_name_, &frame.payload[2], copy_n);
        device_name_[copy_n] = '\0';

        const size_t info_off = name_end + 1u;
        software_ver_ =
            (static_cast<uint32_t>(frame.payload[info_off + 8]) << 24) |
            (static_cast<uint32_t>(frame.payload[info_off + 9]) << 16) |
            (static_cast<uint32_t>(frame.payload[info_off + 10]) << 8) |
            static_cast<uint32_t>(frame.payload[info_off + 11]);
        field_count_ = frame.payload[info_off + 12];
        module_detected_ = true;

        if (field_count_ == 0u) {
            state_ = ElrsParamConfigState::Completed;
            return 0u;
        }

        state_ = ElrsParamConfigState::ReadingParam;
        cur_field_id_ = 1u;
        cur_chunk_idx_ = 0u;
        reass_len_ = 0u;
        attempt_count_ = 1u;
        tx_pending_ = false;
        last_req_ms_ = now_ms;
        return buildCrsfParamReadFrame(out_frame, target_addr_, cur_field_id_, 0u, orig_addr_);
    }

    // 2. 0x2B PARAMETER_SETTINGS_ENTRY: [dest, orig, field_id, chunks_remain, chunk_data...]
    if (frame.type == CrsfConst::kFrameParamSettingsEntry &&
        state_ == ElrsParamConfigState::ReadingParam) {
        if (frame.payload_len < 4u) {
            return 0u;
        }
        const uint8_t field_id = frame.payload[2];
        const uint8_t chunks_remain = frame.payload[3];
        if (field_id != cur_field_id_) {
            return 0u;
        }

        const size_t data_len = frame.payload_len - 4u;
        if (reass_len_ + data_len <= sizeof(reass_buf_)) {
            std::memcpy(&reass_buf_[reass_len_], &frame.payload[4], data_len);
            reass_len_ += data_len;
        } else {
            // Oversized vendor field; skip cleanly
            advanceFieldOrFinish(now_ms);
            return 0u;
        }

        if (chunks_remain > 0u) {
            ++cur_chunk_idx_;
            attempt_count_ = 1u;
            last_req_ms_ = now_ms;
            return buildCrsfParamReadFrame(out_frame, target_addr_, cur_field_id_, cur_chunk_idx_, orig_addr_);
        }

        const size_t write_len = handleReassembledParam(field_id, now_ms, out_frame);
        advanceFieldOrFinish(now_ms);
        if (write_len > 0u) {
            return write_len;  // Emit 0x2D write now; poll() will emit next 0x2C after 20ms settle
        }
        if (state_ == ElrsParamConfigState::ReadingParam && tx_pending_) {
            tx_pending_ = false;
            attempt_count_ = 1u;
            last_req_ms_ = now_ms;
            return buildCrsfParamReadFrame(out_frame, target_addr_, cur_field_id_, 0u, orig_addr_);
        }
    }

    return 0u;
}

// ---------------------------------------------------------------------------
// 5. Unified Portable CRSF Link Engine (Lite & RX)
// ---------------------------------------------------------------------------

void CrsfLinkEngine::init(BoardRole role, const R2MoteConfig& cfg, uint32_t now_ms) {
    role_ = role;
    cfg_ = cfg;

    parser_.reset();
    last_rx_byte_ms_ = now_ms;
    configurator_.start(role, cfg, now_ms);
    rx_telem_sched_.reset();

    link_stats_ = CrsfLinkStatistics{};
    has_link_stats_ = false;
    last_link_stats_ms_ = 0;
    rf_linked_ = false;
    rf_lq_pct_ = 0;
    rf_rssi_dbm_ = -120;

    sent_first_uplink_ = false;
    last_uplink_ms_ = now_ms;
    lite_telemetry_ = DroidTelemetryState{};
    last_bat_0x08_ = CrsfBatterySensor{};
    has_0x80_telemetry_ = false;

    rx_raw_gamepad_ = GamepadState{};
    rx_raw_gamepad_.resetToNeutralDisarmed();
    rx_pro_aux_[0] = CrsfConst::kChannelMid;
    rx_pro_aux_[1] = CrsfConst::kChannelMid;
    rx_pro_aux_[2] = CrsfConst::kChannelMid;
    rx_prev_buttons_ = 0;
    rx_latched_clicks_ = 0;
    rx_has_rc_ = false;
    rx_has_armed_rc_ = false;
    rx_rc_frames_ = 0;
    rx_last_rc_ms_ = 0;
    rx_last_armed_rc_ms_ = 0;
    rx_failsafe_active_ = true;
}

void CrsfLinkEngine::applyConfig(const R2MoteConfig& updated_cfg, uint32_t now_ms) {
    const bool radio_params_changed =
        (updated_cfg.telem_ratio != cfg_.telem_ratio) ||
        (updated_cfg.tx_pwr_mw != cfg_.tx_pwr_mw);
    cfg_ = updated_cfg;
    if (radio_params_changed && role_ == BoardRole::Lite) {
        configurator_.start(role_, cfg_, now_ms);
    }
    evaluateTimeouts(now_ms);
}

void CrsfLinkEngine::handleParsedFrame(const CrsfFrameView& frame,
                                       uint32_t now_ms,
                                       FrameEmitCallback reply_cb,
                                       void* user_ctx) {
    if (frame.type == CrsfConst::kFrameLinkStatistics) {
        CrsfLinkStatistics stats{};
        if (decodeCrsfLinkStatisticsPayload(frame.payload, frame.payload_len, &stats)) {
            link_stats_ = stats;
            has_link_stats_ = true;
            last_link_stats_ms_ = now_ms;
            applyLinkStatisticsToHealth(role_, stats, &rf_linked_, &rf_lq_pct_, &rf_rssi_dbm_);
        }
        return;
    }

    if (frame.type == CrsfConst::kFrameDeviceInfo ||
        frame.type == CrsfConst::kFrameParamSettingsEntry) {
        uint8_t reply[CrsfConst::kMaxFrameSize] = {};
        const size_t n = configurator_.onFrame(frame, now_ms, reply);
        if (n > 0u && reply_cb != nullptr) {
            reply_cb(reply, n, user_ctx);
        }
        return;
    }

    if (role_ == BoardRole::Rx && frame.type == CrsfConst::kFrameRcChannelsPacked) {
        GamepadState decoded{};
        uint16_t pro_aux[3] = {CrsfConst::kChannelMid, CrsfConst::kChannelMid, CrsfConst::kChannelMid};
        if (decodeCrsfRcChannelsPayload(frame.payload, frame.payload_len, now_ms, &decoded, pro_aux)) {
            ++rx_rc_frames_;
            rx_has_rc_ = true;
            rx_last_rc_ms_ = now_ms;
            std::memcpy(rx_pro_aux_, pro_aux, sizeof(rx_pro_aux_));

            if (decoded.armed) {
                const uint16_t rising = static_cast<uint16_t>(
                    decoded.buttons & static_cast<uint16_t>(~rx_prev_buttons_));
                rx_prev_buttons_ = decoded.buttons;
                rx_latched_clicks_ = static_cast<uint16_t>(rx_latched_clicks_ | rising);
                decoded.clicked_buttons = rx_latched_clicks_;

                rx_raw_gamepad_ = decoded;
                rx_has_armed_rc_ = true;
                rx_last_armed_rc_ms_ = now_ms;
                rx_failsafe_active_ = false;

                // Receiving valid RC frames proves the RF link is live even before first 0x14
                if (!has_link_stats_) {
                    rf_linked_ = true;
                }
            } else {
                // Explicit CRSF_CHANNELS_STATUS_ARMED == 0 immediately trips RX failsafe
                rx_prev_buttons_ = 0;
                rx_latched_clicks_ = 0;
                rx_raw_gamepad_ = decoded;
                rx_raw_gamepad_.resetToNeutralDisarmed();
                rx_failsafe_active_ = true;
            }
        }
        return;
    }

    if (role_ == BoardRole::Lite) {
        if (frame.type == CrsfConst::kFrameArdupilotResp) {
            TelemetryKvSlot slots[CrsfConst::kMaxTelemetrySlots] = {};
            size_t count = 0;
            if (decodeCrsfArdupilot0x80Payload(frame.payload, frame.payload_len, slots, &count)) {
                if (applyTelemetry0x80Slots(slots, count, now_ms, &lite_telemetry_) > 0u) {
                    has_0x80_telemetry_ = true;
                }
            }
        } else if (frame.type == CrsfConst::kFrameBatterySensor) {
            CrsfBatterySensor bat{};
            if (decodeCrsfBatterySensorPayload(frame.payload, frame.payload_len, &bat)) {
                last_bat_0x08_ = bat;
                if (!has_0x80_telemetry_ && lite_telemetry_.rx_vin_mv == 0u) {
                    lite_telemetry_.rx_vin_mv = static_cast<uint16_t>(bat.voltage_dv * 100u);
                    lite_telemetry_.last_update_ms = now_ms;
                }
            }
        } else if (frame.type == CrsfConst::kFrameFlightMode) {
            char label[17] = {};
            if (decodeCrsfFlightModePayload(frame.payload, frame.payload_len, label)) {
                std::memcpy(lite_telemetry_.flight_mode_label, label, sizeof(label));
                lite_telemetry_.last_update_ms = now_ms;
            }
        }
    }
}

void CrsfLinkEngine::feedRxBytes(const uint8_t* data,
                                 size_t len,
                                 uint32_t now_ms,
                                 FrameEmitCallback reply_cb,
                                 void* user_ctx) {
    if (data == nullptr || len == 0u) {
        return;
    }
    last_rx_byte_ms_ = now_ms;
    CrsfFrameView frame{};
    for (size_t i = 0; i < len; ++i) {
        if (parser_.feedByte(data[i], &frame)) {
            handleParsedFrame(frame, now_ms, reply_cb, user_ctx);
            while (parser_.pollFrame(&frame)) {
                handleParsedFrame(frame, now_ms, reply_cb, user_ctx);
            }
        }
    }
}

void CrsfLinkEngine::evaluateTimeouts(uint32_t now_ms) {
    const uint32_t fs_limit_ms = std::max<uint16_t>(150u, std::min<uint16_t>(1000u, cfg_.fs_timeout_ms));

    if (role_ == BoardRole::Rx) {
        if (!rx_has_armed_rc_ ||
            !rx_raw_gamepad_.armed ||
            static_cast<uint32_t>(now_ms - rx_last_armed_rc_ms_) > fs_limit_ms) {
            rx_failsafe_active_ = true;
            rx_prev_buttons_ = 0;
            rx_latched_clicks_ = 0;
        }
        // In ELRS 'No Pulses' mode, RF loss stops 0x16 frames immediately; clear fallback rf_linked
        if (!has_link_stats_ &&
            (!rx_has_rc_ || static_cast<uint32_t>(now_ms - rx_last_rc_ms_) > fs_limit_ms)) {
            rf_linked_ = false;
        }
    }

    if (has_link_stats_ &&
        static_cast<uint32_t>(now_ms - last_link_stats_ms_) > CrsfConst::kLinkStatsTimeoutMs) {
        rf_linked_ = false;
        rf_lq_pct_ = 0;
        rf_rssi_dbm_ = -120;
    }
}

bool CrsfLinkEngine::rxFailsafeActive(uint32_t now_ms) {
    evaluateTimeouts(now_ms);
    return rx_failsafe_active_;
}

void CrsfLinkEngine::setRxDroidTelemetry(const DroidTelemetryState& telemetry) {
    rx_telem_sched_.updateState(telemetry);
}

CrsfRxControlSnapshot CrsfLinkEngine::getRxControlSnapshot(uint32_t now_ms, bool consume_clicks) {
    evaluateTimeouts(now_ms);

    CrsfRxControlSnapshot snap{};
    std::memcpy(snap.pro_aux, rx_pro_aux_, sizeof(snap.pro_aux));
    snap.failsafe_active = rx_failsafe_active_;
    snap.rf_linked = rf_linked_;
    snap.rf_lq_pct = rf_lq_pct_;
    snap.rf_rssi_dbm = rf_rssi_dbm_;
    snap.rc_frames_received = rx_rc_frames_;
    snap.last_rc_ms = rx_last_rc_ms_;
    snap.last_armed_rc_ms = rx_last_armed_rc_ms_;

    if (rx_failsafe_active_) {
        snap.gamepad = rx_raw_gamepad_;
        snap.gamepad.resetToNeutralDisarmed();
        const uint32_t fs_limit_ms = std::max<uint16_t>(150u, std::min<uint16_t>(1000u, cfg_.fs_timeout_ms));
        snap.gamepad.connected = rx_has_rc_ &&
                                 (static_cast<uint32_t>(now_ms - rx_last_rc_ms_) <= fs_limit_ms);
    } else {
        snap.gamepad = rx_raw_gamepad_;
        snap.gamepad.clicked_buttons = rx_latched_clicks_;
        if (consume_clicks) {
            rx_latched_clicks_ = 0;
            rx_raw_gamepad_.clicked_buttons = 0;
        }
    }
    return snap;
}

void CrsfLinkEngine::tick(uint32_t now_ms,
                          const GamepadState* lite_gamepad_in,
                          const uint16_t lite_pro_aux_in[3],
                          FrameEmitCallback emit_cb,
                          void* user_ctx) {
    // Recover any valid frame buffered behind a spoofed sync header if UART has been idle >= 5 ms
    if (parser_.bufferedBytes() > 0u &&
        static_cast<uint32_t>(now_ms - last_rx_byte_ms_) >= 5u) {
        CrsfFrameView recovered{};
        while (parser_.bufferedBytes() > 0u) {
            if (parser_.resyncStalledFrame(&recovered)) {
                handleParsedFrame(recovered, now_ms, emit_cb, user_ctx);
                while (parser_.pollFrame(&recovered)) {
                    handleParsedFrame(recovered, now_ms, emit_cb, user_ctx);
                }
            }
        }
    }

    evaluateTimeouts(now_ms);

    uint8_t frame[CrsfConst::kMaxFrameSize] = {};

    // 1. Non-blocking boot parameter configurator (both Lite and RX)
    const size_t cfg_len = configurator_.poll(now_ms, frame);
    if (cfg_len > 0u && emit_cb != nullptr) {
        emit_cb(frame, cfg_len, user_ctx);
    }

    if (role_ == BoardRole::Lite) {
        // 2. 333 Hz (3 ms) 23-byte CRSF 0x16 Full Res 12ch Mixed uplink
        if (!sent_first_uplink_ ||
            static_cast<uint32_t>(now_ms - last_uplink_ms_) >= CrsfConst::kUplinkPeriodMs) {
            GamepadState safe_gp{};
            if (lite_gamepad_in != nullptr) {
                safe_gp = *lite_gamepad_in;
            }
            if (!safe_gp.connected || !safe_gp.armed) {
                const uint8_t bat = safe_gp.battery_pct;
                const bool conn = safe_gp.connected;
                safe_gp.resetToNeutralDisarmed();
                safe_gp.battery_pct = bat;
                safe_gp.connected = conn;
            }

            uint8_t rc_frame[CrsfConst::kRcFrame23WireSize] = {};
            const size_t rc_len = encodeCrsfRcChannelsFrame(
                safe_gp, rc_frame, lite_pro_aux_in, /*include_status_byte=*/true);
            sent_first_uplink_ = true;
            last_uplink_ms_ = now_ms;
            if (emit_cb != nullptr) {
                emit_cb(rc_frame, rc_len, user_ctx);
            }
        }
    } else {
        // 3. RX downlink telemetry: 0x80 (0xF2) dirty-slot / 1 Hz + 0x21 + 0x08
        // Emit at most 3 due frames per tick (e.g. 1 Hz boundary) without starving UART1
        for (int i = 0; i < 3; ++i) {
            const size_t t_len = rx_telem_sched_.pollNextFrame(
                now_ms, rx_failsafe_active_, !rx_failsafe_active_, frame);
            if (t_len == 0u) {
                break;
            }
            if (emit_cb != nullptr) {
                emit_cb(frame, t_len, user_ctx);
            }
        }
    }
}

}  // namespace r2mote
