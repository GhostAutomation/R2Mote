#pragma once

#include <cstddef>
#include <cstdint>

#include "r2mote_crsf_frames.h"
#include "r2mote_nvs.h"
#include "r2mote_types.h"

// Portable, Zero-Heap Stock ExpressLRS v4 CRSF Link Driver Core (Issue #15)
// Authoritative References: ADR 0001, ADR 0003, ADR 0004, ADR 0005, ExpressLRS v4 OTA.cpp & CRSFEndpoint.cpp
//
// Responsibilities:
//   1. Uplink 333 Hz (3 ms) 23-byte CRSF 0x16 ("Full Res 12ch Mixed") encoder & RX decoder
//      - Byte 23 (payload[22]): CRSF_CHANNELS_STATUS_ARMED (bit 0) so CH5 remains 10-bit proportional
//      - CH1..CH4: 4 sticks (-32767..+32767 <-> 172..1811, exact center 992 <-> 0)
//      - CH5..CH6: 2 triggers (0..1023 << 1 -> 0..2046, lossless across OTA_Packet8_s >> 1 / << 1)
//      - CH7..CH8: 16-bit buttons (buttonsLo << 1, buttonsHi << 1, atomic in chHigh of isHighAux=false)
//      - CH9:      gamepad battery_pct << 1 (0..100% and 255 unknown, lossless in isHighAux=true)
//      - CH10..12: reserved R2Mote Pro proportional/switch channels (default neutral 992)
//      - CH14:     BIT_to_CRSF(armed) (1792 armed / 191 disarmed) matching ELRS v4 OTA.cpp UnpackChannelData8ch
//   2. Byte-by-byte CRSF stream parser with sliding-window noise resynchronization + 0x14 LINK_STATISTICS
//   3. Downlink CRSF 0x80 (sub-type 0xF2, 0x5200..0x520F) FIFO-safe dirty-slot scheduler (count 1..9,
//      >= 200 ms / <= 5 Hz event rate-limit + 1 Hz full refresh) + 0x08 BATTERY_SENSOR + 0x21 FLIGHT_MODE
//   4. Non-blocking boot-time ExpressLRS v4 CRSF parameter configurator (0x28/0x29/0x2C/0x2B/0x2D)

namespace r2mote {

namespace CrsfConst {
constexpr uint32_t kBaudRate                 = 420000u;
constexpr uint32_t kUplinkPeriodMs           = 3u;       // 333.3 Hz
constexpr size_t kMaxFrameSize               = 64u;
constexpr uint8_t kMinLengthField            = 2u;       // Type + CRC8
constexpr uint8_t kMaxLengthField            = 62u;      // 64 - 2 (Sync + Len)

// CRSF Sync & Device Addresses (crsf_protocol.h)
constexpr uint8_t kAddrBroadcast             = 0x00u;
constexpr uint8_t kSyncByte                  = 0xC8u;
constexpr uint8_t kAddrFlightController      = 0xC8u;
constexpr uint8_t kAddrRadioTransmitter      = 0xEAu;
constexpr uint8_t kAddrReceiver              = 0xECu;
constexpr uint8_t kAddrTransmitter           = 0xEEu;
constexpr uint8_t kAddrElrsLua               = 0xEFu;

// CRSF Frame Types
constexpr uint8_t kFrameBatterySensor        = 0x08u;
constexpr uint8_t kFrameLinkStatistics       = 0x14u;
constexpr uint8_t kFrameRcChannelsPacked     = 0x16u;
constexpr uint8_t kFrameFlightMode           = 0x21u;
constexpr uint8_t kFrameDevicePing           = 0x28u;
constexpr uint8_t kFrameDeviceInfo           = 0x29u;
constexpr uint8_t kFrameParamSettingsEntry   = 0x2Bu;
constexpr uint8_t kFrameParamRead            = 0x2Cu;
constexpr uint8_t kFrameParamWrite           = 0x2Du;
constexpr uint8_t kFrameElrsStatus           = 0x2Eu;
constexpr uint8_t kFrameCommand              = 0x32u;
constexpr uint8_t kFrameArdupilotResp        = 0x80u;

// CRSF Parameter Data Types (crsf_value_type_e)
constexpr uint8_t kParamTypeUint8            = 0u;
constexpr uint8_t kParamTypeInt8             = 1u;
constexpr uint8_t kParamTypeUint16           = 2u;
constexpr uint8_t kParamTypeInt16            = 3u;
constexpr uint8_t kParamTypeTextSelection    = 9u;
constexpr uint8_t kParamTypeString           = 10u;
constexpr uint8_t kParamTypeFolder           = 11u;
constexpr uint8_t kParamTypeInfo             = 12u;
constexpr uint8_t kParamTypeCommand          = 13u;
constexpr uint8_t kParamTypeMask             = 0x7Fu;

// 11-bit RC Channel Scaling & ELRS v4 Extended 0x16 Status Byte
constexpr uint16_t kChannelExtMin            = 0u;
constexpr uint16_t kChannelStdMin            = 172u;     // 988 us (-100%)
constexpr uint16_t kChannelVal1000           = 191u;     // 1000 us (BIT_to_CRSF(0))
constexpr uint16_t kChannelMid               = 992u;     // 1500 us (0% center)
constexpr uint16_t kChannelVal2000           = 1792u;    // 2000 us (BIT_to_CRSF(1))
constexpr uint16_t kChannelStdMax            = 1811u;    // 2012 us (+100%)
constexpr uint16_t kChannelExtMax            = 1984u;    // 2120 us (+121.1%)
constexpr uint16_t kChannelRawMax            = 2047u;    // 11-bit container max

constexpr uint8_t kChannelsStatusArmed       = 0x01u;    // bit(0): CRSF_CHANNELS_STATUS_ARMED
constexpr uint8_t kChannelsStatusArmModeCh5  = 0x02u;    // bit(1): CRSF_CHANNELS_STATUS_ARMING_MODE_CH5

constexpr size_t kRcPayload22Bytes           = 22u;
constexpr size_t kRcPayload23Bytes           = 23u;
constexpr size_t kRcFrame22WireSize          = 26u;      // Sync + Len(24) + Type(0x16) + 22B + CRC8
constexpr size_t kRcFrame23WireSize          = 27u;      // Sync + Len(25) + Type(0x16) + 23B + CRC8

// Downlink Telemetry Cadence & FIFO Safety Rules (ADR 0001 & ADR 0005)
constexpr uint8_t kArdupilotSubTypeMulti     = 0xF2u;
constexpr size_t kMinTelemetrySlots          = 1u;
constexpr size_t kMaxTelemetrySlots          = 9u;       // Strict 1..9 (never 0 or 0xC8/0xEA/0xEC/0xEE)
constexpr uint32_t kTelemetryDirtyMinMs      = 200u;     // <= 5 Hz dirty-slot rate limit
constexpr uint32_t kTelemetryRefreshMs       = 1000u;    // 1 Hz full periodic refresh
constexpr uint32_t kCompanionRefreshMs       = 1000u;    // 1 Hz 0x08 & 0x21 refresh
constexpr uint32_t kFlightModeChangeMinMs    = 200u;     // >= 200 ms on 0x21 mode text change
constexpr uint32_t kLinkStatsTimeoutMs       = 1500u;    // LinkStats silence timeout (> 3 x 512 ms)

// Non-blocking Boot Parameter Configurator Timing
constexpr uint32_t kParamPingTimeoutMs       = 250u;
constexpr uint8_t kParamMaxPingAttempts      = 3u;
constexpr uint32_t kParamReadTimeoutMs       = 150u;
constexpr uint8_t kParamMaxReadRetries       = 3u;
constexpr uint32_t kParamPassSettleMs        = 50u;
constexpr uint8_t kDefaultElrsTxWifiFieldId  = 0x0Eu;
}  // namespace CrsfConst

// ---------------------------------------------------------------------------
// 1. Uplink 0x16 (Full Res 12ch Mixed) Channel Packing & ExpressLRS OTA Math
// ---------------------------------------------------------------------------

uint16_t encodeStickToCrsf11(int16_t axis);
int16_t decodeStickFromCrsf11(uint16_t ch11);

void packCrsf16Channels(const uint16_t channels[16], uint8_t out_22[22]);
void unpackCrsf16Channels(const uint8_t in_22[22], uint16_t out_channels[16]);

// Encodes R2Mote GamepadState (+ optional 3 reserved R2Mote Pro channels CH10..CH12) into a
// 27-byte (len=25, 23B payload with CRSF_CHANNELS_STATUS_ARMED, default) or 26-byte (len=24, 22B)
// CRSF 0x16 frame.
size_t encodeCrsfRcChannelsFrame(const GamepadState& state,
                                 uint8_t out_frame[CrsfConst::kRcFrame23WireSize],
                                 const uint16_t pro_aux[3] = nullptr,
                                 bool include_status_byte = true,
                                 uint8_t sync_byte = CrsfConst::kAddrTransmitter);

// Decodes either a 22-byte (len=24, standard ELRS RX output using CH14 BIT_to_CRSF(isArmed))
// or 23-byte (len=25, explicit payload[22] bit0 = armed) CRSF 0x16 payload.
bool decodeCrsfRcChannelsPayload(const uint8_t* payload,
                                 size_t payload_len,
                                 uint32_t now_ms,
                                 GamepadState* out_state,
                                 uint16_t out_pro_aux[3] = nullptr);

// Exact ExpressLRS v4 OTA.cpp / crsf_protocol.h reference conversions for primary-source verification
uint16_t elrsFmap(uint16_t x, uint16_t in_min, uint16_t in_max, uint16_t out_min, uint16_t out_max);
uint16_t elrsCrsfToUint10(uint16_t ch11);
uint16_t elrsUint10ToCrsf(uint16_t val10);
constexpr uint16_t elrsDecimate11To10Div2(uint16_t ch11) { return static_cast<uint16_t>((ch11 >> 1) & 0x3FFu); }
constexpr uint16_t elrsUnpack10ToUInt11Mult2(uint16_t val10) { return static_cast<uint16_t>((val10 & 0x3FFu) << 1); }

// Exact 13-byte ExpressLRS v4 OTA_Packet8_s ("Full Res 12ch Mixed") simulator:
// Packs 4x10-bit chLow + 4x10-bit chHigh + isHighAux + isArmed into 13-byte OTA8 packet
// and unpacks on RX into 22-byte CRSF 0x16 RX output (including CH14 BIT_to_CRSF(isArmed)).
struct ElrsSimulatedOta8Packet {
    uint8_t header = 0;         // bit0=isArmed, bit1=isHighAux, bits[4:2]=pwr, bit5=ack, bits[7:6]=type
    uint8_t ch_low[5] = {};     // 4 x 10-bit channels (CH1..CH4)
    uint8_t ch_high[5] = {};    // 4 x 10-bit channels (CH5..CH8 when !isHighAux, CH9..CH12 when isHighAux)
    uint8_t crc16_le[2] = {};   // ELRS_CRC16_POLY = 0x3D65 (little-endian wire bytes 11..12)
};
static_assert(sizeof(ElrsSimulatedOta8Packet) == 13, "OTA_Packet8_s must be 13 bytes");

void simulateElrsOta8Pack12chMixed(const uint8_t tx_crsf_frame[CrsfConst::kRcFrame23WireSize],
                                   bool is_high_aux,
                                   ElrsSimulatedOta8Packet* out_ota8);

bool simulateElrsOta8Unpack12chMixed(const ElrsSimulatedOta8Packet& ota8,
                                     uint16_t rx_channel_state[16],
                                     uint8_t out_rx_crsf22_frame[CrsfConst::kRcFrame22WireSize]);

// ---------------------------------------------------------------------------
// 2. Byte-by-Byte CRSF Stream Parser & 0x14 LINK_STATISTICS
// ---------------------------------------------------------------------------

struct CrsfFrameView {
    uint8_t sync_byte = 0;
    uint8_t length = 0;
    uint8_t type = 0;
    const uint8_t* payload = nullptr;
    size_t payload_len = 0;
    uint8_t crc = 0;
};

constexpr bool isValidCrsfSyncByte(uint8_t b) {
    return (b == CrsfConst::kSyncByte) ||
           (b == CrsfConst::kAddrRadioTransmitter) ||
           (b == CrsfConst::kAddrReceiver) ||
           (b == CrsfConst::kAddrTransmitter) ||
           (b == CrsfConst::kAddrElrsLua);
}

class CrsfStreamParser {
public:
    void reset();

    // Feeds one byte; returns true and populates *out_frame when a complete valid CRSF frame is parsed.
    // On invalid length (<2 or >62) or CRC8 (0xD5) mismatch, slides window by 1 byte to resync
    // without losing any valid frame embedded immediately behind UART noise!
    bool feedByte(uint8_t byte, CrsfFrameView* out_frame);

    // Drains any additional complete valid frame already buffered after a multi-byte resync shift.
    bool pollFrame(CrsfFrameView* out_frame);

    // Invoked after a UART inter-byte idle gap (>= 5 ms; max 64B frame at 420 kbaud = 1.52 ms)
    // to discard a stalled/spoofed sync header and recover any complete valid frame behind it.
    bool resyncStalledFrame(CrsfFrameView* out_frame);

    size_t bufferedBytes() const { return len_; }
    uint32_t validFrames() const { return valid_frames_; }
    uint32_t crcErrors() const { return crc_errors_; }
    uint32_t framingResyncs() const { return framing_resyncs_; }

private:
    void discardLeadingNonSync();
    void shiftLeft(size_t n);
    bool tryExtractFrame(CrsfFrameView* out_frame);

    uint8_t buf_[CrsfConst::kMaxFrameSize] = {};
    uint8_t latched_[CrsfConst::kMaxFrameSize] = {};
    size_t len_ = 0;
    uint32_t valid_frames_ = 0;
    uint32_t crc_errors_ = 0;
    uint32_t framing_resyncs_ = 0;
};

struct CrsfLinkStatistics {
    uint8_t uplink_rssi_1_neg_dbm = 0;
    uint8_t uplink_rssi_2_neg_dbm = 0;
    uint8_t uplink_lq_pct = 0;
    int8_t uplink_snr_db = 0;
    uint8_t active_antenna = 0;
    uint8_t rf_mode = 0;
    uint8_t uplink_tx_power_enum = 0;
    uint8_t downlink_rssi_neg_dbm = 0;
    uint8_t downlink_lq_pct = 0;
    int8_t downlink_snr_db = 0;
};

size_t encodeCrsfLinkStatisticsFrame(const CrsfLinkStatistics& stats,
                                     uint8_t out_frame[14],
                                     uint8_t sync_byte = CrsfConst::kSyncByte);

bool decodeCrsfLinkStatisticsPayload(const uint8_t* payload,
                                     size_t payload_len,
                                     CrsfLinkStatistics* out_stats);

void applyLinkStatisticsToHealth(BoardRole role,
                                 const CrsfLinkStatistics& stats,
                                 bool* out_rf_linked,
                                 uint8_t* out_rf_lq_pct,
                                 int8_t* out_rf_rssi_dbm);

// ---------------------------------------------------------------------------
// 3. Downlink CRSF 0x80 (0xF2, 0x5200..0x520F), 0x08, & 0x21 Telemetry
// ---------------------------------------------------------------------------

struct TelemetryKvSlot {
    uint16_t appid = 0;
    uint32_t value = 0;
};

uint32_t packTelemetrySlot0x5200(const DroidTelemetryState& st);
uint32_t packTelemetrySlot0x5201(const DroidTelemetryState& st);
uint32_t packTelemetrySlot0x5202(const DroidTelemetryState& st);
uint32_t packTelemetrySlot0x5203(const DroidTelemetryState& st);
uint32_t packTelemetrySlot0x5204(const DroidTelemetryState& st);
uint32_t packTelemetrySlot0x5205(const DroidTelemetryState& st);

// Encodes 1..9 key-value slots into CRSF 0x80 sub-type 0xF2. Returns 0 if count < 1 or count > 9.
size_t encodeCrsfArdupilot0x80Frame(const TelemetryKvSlot* slots,
                                    size_t count,
                                    uint8_t out_frame[CrsfConst::kMaxFrameSize],
                                    uint8_t sync_byte = CrsfConst::kAddrRadioTransmitter);

// Decodes CRSF 0x80 sub-type 0xF2 payload; strictly requires sub_type == 0xF2 and 1 <= count <= 9.
bool decodeCrsfArdupilot0x80Payload(const uint8_t* payload,
                                    size_t payload_len,
                                    TelemetryKvSlot out_slots[CrsfConst::kMaxTelemetrySlots],
                                    size_t* out_count);

// Applies decoded 0x5200..0x520F slots onto DroidTelemetryState in place.
size_t applyTelemetry0x80Slots(const TelemetryKvSlot* slots,
                               size_t count,
                               uint32_t now_ms,
                               DroidTelemetryState* state);

// Standard CRSF 0x08 BATTERY_SENSOR (big-endian 0.1V, 0.1A, 24-bit mAh, uint8 %)
struct CrsfBatterySensor {
    uint16_t voltage_dv = 0;    // 0.1V units (e.g. 252 = 25.2V)
    uint16_t current_da = 0;    // 0.1A units
    uint32_t capacity_mah = 0;  // 24-bit mAh
    uint8_t remaining_pct = 0;  // 0..100%
};

size_t encodeCrsfBatterySensorFrame(const CrsfBatterySensor& bat,
                                    uint8_t out_frame[12],
                                    uint8_t sync_byte = CrsfConst::kSyncByte);

size_t encodeDroidBatterySensorFrame(const DroidTelemetryState& st,
                                     uint8_t out_frame[12],
                                     uint8_t sync_byte = CrsfConst::kSyncByte);

bool decodeCrsfBatterySensorPayload(const uint8_t* payload,
                                    size_t payload_len,
                                    CrsfBatterySensor* out_bat);

// Standard CRSF 0x21 FLIGHT_MODE (NUL-terminated <= 16 ASCII chars)
void formatEffectiveFlightModeLabel(const DroidTelemetryState& st,
                                    bool rx_failsafe,
                                    bool rx_armed,
                                    char out_label[17]);

size_t encodeCrsfFlightModeFrame(const char* label,
                                 uint8_t out_frame[22],
                                 uint8_t sync_byte = CrsfConst::kSyncByte);

bool decodeCrsfFlightModePayload(const uint8_t* payload,
                                 size_t payload_len,
                                 char out_label[17]);

// FIFO-safe dirty-slot downlink scheduler on R2Mote RX (ADR 0001 & ADR 0005):
//   - Dirty-slot 0x80 (0xF2) frames rate-limited to <= 5 Hz (>= 200 ms), holding dirty flags
//     across rapid changes so rumble_seq / alarm transitions are never dropped!
//   - Full active-slot 0x80 (0xF2) refresh every 1,000 ms (1 Hz), omitting 0x5202/0x5203 when 0.
//   - Companion 0x08 (BATTERY_SENSOR) at 1 Hz and 0x21 (FLIGHT_MODE) on change (>= 200 ms) + 1 Hz.
class RxTelemetryScheduler {
public:
    enum DirtyBit : uint8_t {
        kDirty0x5200 = (1u << 0),
        kDirty0x5201 = (1u << 1),
        kDirty0x5202 = (1u << 2),
        kDirty0x5203 = (1u << 3),
        kDirty0x5204 = (1u << 4),
        kDirty0x5205 = (1u << 5),
        kDirty0x520E = (1u << 6),
        kDirty0x520F = (1u << 7),
    };

    void reset();

    // Updates state and marks any changed slots dirty (holding dirty bits until emitted).
    void updateState(const DroidTelemetryState& next_state);

    // Explicitly marks custom_0 / custom_1 dirty even if set to 0.
    void markCustomSlotDirty(bool custom0, bool custom1);

    const DroidTelemetryState& state() const { return current_; }
    uint8_t dirtyMask() const { return dirty_mask_; }

    // Polls for the next outbound telemetry CRSF frame (0x80, 0x21, or 0x08) ready at now_ms.
    // Returns frame byte length (> 0) when a frame is emitted, or 0 when nothing is due.
    size_t pollNextFrame(uint32_t now_ms,
                         bool rx_failsafe,
                         bool rx_armed,
                         uint8_t out_frame[CrsfConst::kMaxFrameSize]);

private:
    size_t buildFull0x80(uint8_t out_frame[CrsfConst::kMaxFrameSize]);
    size_t buildDirty0x80(uint8_t out_frame[CrsfConst::kMaxFrameSize]);

    DroidTelemetryState current_{};
    DroidTelemetryState baseline_{};
    bool has_baseline_ = false;
    uint8_t dirty_mask_ = 0;
    uint8_t custom_explicit_dirty_ = 0;
    uint8_t tx_frame_seq_ = 0;

    bool sent_initial_0x80_ = false;
    uint32_t last_0x80_ms_ = 0;
    uint32_t last_full_0x80_ms_ = 0;

    bool sent_initial_0x08_ = false;
    uint32_t last_0x08_ms_ = 0;

    bool sent_initial_0x21_ = false;
    uint32_t last_0x21_ms_ = 0;
    char last_0x21_label_[17] = {};
};

// ---------------------------------------------------------------------------
// 4. Non-Blocking Boot-Time ExpressLRS v4 CRSF Parameter Configurator
// ---------------------------------------------------------------------------

enum class ElrsParamConfigState : uint8_t {
    Idle            = 0,
    Pinging         = 1,
    SettlingPass    = 2,
    ReadingParam    = 3,
    Completed       = 4,
    ModuleAbsent    = 5,
};

size_t buildCrsfDevicePingFrame(uint8_t out_frame[6],
                                uint8_t dest_addr,
                                uint8_t orig_addr = CrsfConst::kAddrRadioTransmitter);

size_t buildCrsfParamReadFrame(uint8_t out_frame[8],
                               uint8_t dest_addr,
                               uint8_t field_id,
                               uint8_t chunk_idx,
                               uint8_t orig_addr = CrsfConst::kAddrRadioTransmitter);

size_t buildCrsfParamWriteFrame(uint8_t out_frame[8],
                                uint8_t dest_addr,
                                uint8_t field_id,
                                uint8_t value,
                                uint8_t orig_addr = CrsfConst::kAddrRadioTransmitter);

class ElrsParamConfigurator {
public:
    void start(BoardRole role, const R2MoteConfig& cfg, uint32_t now_ms);

    ElrsParamConfigState state() const { return state_; }
    bool isBusy() const {
        return state_ == ElrsParamConfigState::Pinging ||
               state_ == ElrsParamConfigState::SettlingPass ||
               state_ == ElrsParamConfigState::ReadingParam;
    }
    bool moduleDetected() const { return module_detected_; }
    const char* deviceName() const { return device_name_; }
    uint8_t totalFields() const { return field_count_; }
    uint8_t discoveredWifiFieldId() const { return wifi_field_id_; }
    uint8_t writesIssued() const { return writes_issued_; }

    // Builds CRSF 0x2D PARAMETER_WRITE TX Wi-Fi trigger using discovered Enable WiFi field ID
    // (or fallback 0x0E if no ELRS TX module was enumerated).
    size_t buildTxWifiTriggerFrame(uint8_t out_frame[8]) const;

    // Non-blocking periodic poll: returns >0 bytes in out_frame when a 0x28 or 0x2C frame is due.
    size_t poll(uint32_t now_ms, uint8_t out_frame[CrsfConst::kMaxFrameSize]);

    // Processes an incoming CRSF frame (0x29 DEVICE_INFO or 0x2B PARAMETER_SETTINGS_ENTRY).
    // Returns >0 bytes in out_frame if an immediate 0x2C (next chunk/field) or 0x2D write is queued.
    size_t onFrame(const CrsfFrameView& frame,
                   uint32_t now_ms,
                   uint8_t out_frame[CrsfConst::kMaxFrameSize]);

private:
    size_t handleReassembledParam(uint8_t field_id,
                                  uint32_t now_ms,
                                  uint8_t out_frame[CrsfConst::kMaxFrameSize]);
    void advanceFieldOrFinish(uint32_t now_ms);

    BoardRole role_ = BoardRole::Lite;
    R2MoteConfig cfg_{};
    uint8_t target_addr_ = CrsfConst::kAddrTransmitter;
    uint8_t orig_addr_ = CrsfConst::kAddrRadioTransmitter;

    ElrsParamConfigState state_ = ElrsParamConfigState::Idle;
    bool module_detected_ = false;
    char device_name_[32] = {};
    uint32_t software_ver_ = 0;
    uint8_t field_count_ = 0;

    uint8_t attempt_count_ = 0;
    bool tx_pending_ = false;
    uint32_t last_req_ms_ = 0;
    uint32_t settle_start_ms_ = 0;

    uint8_t cur_field_id_ = 1;
    uint8_t cur_chunk_idx_ = 0;
    uint8_t reass_buf_[260] = {};
    size_t reass_len_ = 0;

    bool need_second_pass_ = false;
    uint8_t pass_num_ = 0;
    uint8_t wifi_field_id_ = 0;
    uint8_t writes_issued_ = 0;
};

// ---------------------------------------------------------------------------
// 5. Unified Portable CRSF Link Engine (Lite & RX)
// ---------------------------------------------------------------------------

struct CrsfRxControlSnapshot {
    GamepadState gamepad{};
    uint16_t pro_aux[3] = {CrsfConst::kChannelMid, CrsfConst::kChannelMid, CrsfConst::kChannelMid};
    bool failsafe_active = true;
    bool rf_linked = false;
    uint8_t rf_lq_pct = 0;
    int8_t rf_rssi_dbm = -120;
    uint32_t rc_frames_received = 0;
    uint32_t last_rc_ms = 0;
    uint32_t last_armed_rc_ms = 0;
};

class CrsfLinkEngine {
public:
    void init(BoardRole role, const R2MoteConfig& cfg, uint32_t now_ms);
    void applyConfig(const R2MoteConfig& updated_cfg, uint32_t now_ms);

    // Feeds raw UART1 RX bytes into the CRSF stream parser and updates link stats,
    // boot parameter configurator, RX RC channels (on RX), and DroidTelemetryState (on Lite).
    // Invokes optional tx_reply_cb whenever the boot configurator emits a 0x2C/0x2D response.
    using FrameEmitCallback = void (*)(const uint8_t* data, size_t len, void* user_ctx);
    void feedRxBytes(const uint8_t* data,
                     size_t len,
                     uint32_t now_ms,
                     FrameEmitCallback reply_cb = nullptr,
                     void* user_ctx = nullptr);

    // Periodic non-blocking tick:
    //   - Advances boot parameter configurator timeouts/retries
    //   - Evaluates link-stats timeout and RX Hop-2 failsafe timeout (cfg.fs_timeout_ms)
    //   - On Lite: emits 333 Hz (3 ms) 23-byte 0x16 uplink frame when due
    //   - On RX: emits due 0x80 (0xF2), 0x21, and 0x08 downlink telemetry frames
    void tick(uint32_t now_ms,
              const GamepadState* lite_gamepad_in,
              const uint16_t lite_pro_aux_in[3],
              FrameEmitCallback emit_cb,
              void* user_ctx = nullptr);

    // RX-side: updates outbound DroidTelemetryState (marks changed 0x5200..0x520F slots dirty)
    void setRxDroidTelemetry(const DroidTelemetryState& telemetry);
    void markRxCustomTelemetryDirty(bool custom0, bool custom1) {
        rx_telem_sched_.markCustomSlotDirty(custom0, custom1);
    }

    // RX-side: retrieves reconstructed GamepadState + Pro aux + Hop-2 failsafe snapshot (#16 CAN/OSD)
    CrsfRxControlSnapshot getRxControlSnapshot(uint32_t now_ms, bool consume_clicks = true);

    // Lite & RX: latest DroidTelemetryState (decoded on Lite, scheduled on RX)
    const DroidTelemetryState& telemetry() const {
        return (role_ == BoardRole::Rx) ? rx_telem_sched_.state() : lite_telemetry_;
    }

    const CrsfLinkStatistics& linkStats() const { return link_stats_; }
    const CrsfBatterySensor& lastBatterySensor0x08() const { return last_bat_0x08_; }
    const CrsfStreamParser& parser() const { return parser_; }
    const ElrsParamConfigurator& paramConfigurator() const { return configurator_; }

    bool rfLinked() const { return rf_linked_; }
    uint8_t rfLqPct() const { return rf_lq_pct_; }
    int8_t rfRssiDbm() const { return rf_rssi_dbm_; }
    bool rxFailsafeActive(uint32_t now_ms);

    size_t buildTxWifiTriggerFrame(uint8_t out_frame[8]) const {
        return configurator_.buildTxWifiTriggerFrame(out_frame);
    }

private:
    void handleParsedFrame(const CrsfFrameView& frame,
                           uint32_t now_ms,
                           FrameEmitCallback reply_cb,
                           void* user_ctx);
    void evaluateTimeouts(uint32_t now_ms);

    BoardRole role_ = BoardRole::Lite;
    R2MoteConfig cfg_{};

    CrsfStreamParser parser_{};
    uint32_t last_rx_byte_ms_ = 0;
    ElrsParamConfigurator configurator_{};
    RxTelemetryScheduler rx_telem_sched_{};

    // Link health (both Lite & RX)
    CrsfLinkStatistics link_stats_{};
    bool has_link_stats_ = false;
    uint32_t last_link_stats_ms_ = 0;
    bool rf_linked_ = false;
    uint8_t rf_lq_pct_ = 0;
    int8_t rf_rssi_dbm_ = -120;

    // Lite 333 Hz uplink timer & decoded downlink telemetry
    bool sent_first_uplink_ = false;
    uint32_t last_uplink_ms_ = 0;
    DroidTelemetryState lite_telemetry_{};
    CrsfBatterySensor last_bat_0x08_{};
    bool has_0x80_telemetry_ = false;

    // RX 333 Hz decoded RC channels, rising-edge click latch, & Hop-2 failsafe state
    GamepadState rx_raw_gamepad_{};
    uint16_t rx_pro_aux_[3] = {CrsfConst::kChannelMid, CrsfConst::kChannelMid, CrsfConst::kChannelMid};
    uint16_t rx_prev_buttons_ = 0;
    uint16_t rx_latched_clicks_ = 0;
    bool rx_has_rc_ = false;
    bool rx_has_armed_rc_ = false;
    uint32_t rx_rc_frames_ = 0;
    uint32_t rx_last_rc_ms_ = 0;
    uint32_t rx_last_armed_rc_ms_ = 0;
    bool rx_failsafe_active_ = true;
};

}  // namespace r2mote
