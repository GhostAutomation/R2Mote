#pragma once

#include <cstddef>
#include <cstdint>

#include "r2mote_types.h"

// Dual-OTA Binary Target Sentinel (.rodata_custom_desc @ 0x120) & RTC Maintenance Token
// Authoritative Reference: ADR 0003 & GitHub Issue #13

namespace r2mote {

// ESP-IDF image layout before .rodata_custom_desc:
//   0x000..0x017 (24 B)  : esp_image_header_t (magic byte 0xE9 at offset 0x000)
//   0x018..0x01F (8 B)   : esp_image_segment_header_t (DROM segment 0)
//   0x020..0x11F (256 B) : esp_app_desc_t (.rodata_desc, magic 0xABCD5432 at 0x020)
//   0x120..0x15F (64 B)  : R2MoteImageSentinel (.rodata_custom_desc)
constexpr uint8_t kEspImageHeaderMagic     = 0xE9u;
constexpr uint32_t kEspAppDescMagic        = 0xABCD5432u;
constexpr uint32_t kR2MoteSentinelMagic    = 0xBEEFCAFEu;
constexpr uint16_t kR2MoteSentinelVersion  = 1u;
constexpr size_t kR2MoteSentinelOffset     = 0x120u;  // 288 bytes into firmware.bin
constexpr size_t kR2MoteSentinelWindowEnd  = kR2MoteSentinelOffset + 64u;  // 0x160 = 352 bytes

struct __attribute__((packed)) R2MoteImageSentinel {
    uint32_t magic;           // Must equal 0xBEEFCAFE (little-endian: FE CA EF BE)
    uint16_t struct_version;  // 1
    uint16_t header_size;     // 64
    char role[16];            // "R2MOTE_LITE" or "R2MOTE_RX" (NUL-padded)
    char fw_version[16];      // e.g. "0.1.0" (NUL-padded)
    uint8_t flash_mb;         // 4 or 8
    uint8_t feature_flags;    // bit0 = rumble compiled
    uint8_t reserved[22];     // Zero-padded to 64 bytes
};

static_assert(sizeof(R2MoteImageSentinel) == 64, "R2MoteImageSentinel must be 64 bytes");

enum class OtaSentinelStatus : uint8_t {
    NeedMoreBytes      = 0,
    Valid              = 1,
    BadEspImageHeader  = 2,
    BadSentinelMagic   = 3,
    RoleMismatch       = 4,
    TruncatedImage     = 5,
};

const char* otaSentinelStatusString(OtaSentinelStatus status);

// Stateful chunk-streaming validator for HTTP POST /update:
// Accumulates the first 0x160 (352) bytes across arbitrary TCP chunk boundaries
// and validates 0xE9 ESP header + 0xBEEFCAFE sentinel + exact board role ("R2MOTE_LITE"
// vs "R2MOTE_RX") BEFORE allowing esp_ota_end() (and before erasing flash on normal chunks).
class OtaSentinelStreamValidator {
public:
    explicit OtaSentinelStreamValidator(const char* expected_role);

    void reset();
    OtaSentinelStatus feed(const uint8_t* chunk, size_t len);
    OtaSentinelStatus finishStream() const;

    OtaSentinelStatus status() const { return status_; }
    size_t totalBytesSeen() const { return total_seen_; }
    const R2MoteImageSentinel& parsedSentinel() const { return parsed_; }

    const uint8_t* headerBuffer() const { return header_buf_; }
    size_t headerBufferedLen() const { return buffered_len_; }

private:
    OtaSentinelStatus validateBufferedHeader();

    const char* expected_role_;
    uint8_t header_buf_[kR2MoteSentinelWindowEnd] = {};
    size_t buffered_len_ = 0;
    size_t total_seen_ = 0;
    OtaSentinelStatus status_ = OtaSentinelStatus::NeedMoreBytes;
    R2MoteImageSentinel parsed_{};
};

// ---------------------------------------------------------------------------
// RTC_NOINIT_ATTR Maintenance Mode Warm-Reboot Token (< 300 ms reboot split)
// ---------------------------------------------------------------------------
constexpr uint32_t kRtcMaintMagicHi = 0x52324D54u;  // "R2MT"
constexpr uint32_t kRtcMaintMagicLo = 0x4D41494Eu;  // "MAIN"
constexpr uint32_t kRtcMaintXorSalt = 0xA55AA55Au;

enum class MaintenanceEntryReason : uint32_t {
    None             = 0,
    ButtonHold5s     = 1,
    WebSerialCommand = 2,
};

struct RtcMaintenanceToken {
    uint32_t magic_hi;
    uint32_t magic_lo;
    uint32_t reason_code;
    uint32_t checksum_xor;
};

static_assert(sizeof(RtcMaintenanceToken) == 16, "RtcMaintenanceToken must be 16 bytes");

RtcMaintenanceToken makeMaintenanceToken(MaintenanceEntryReason reason);
bool isValidMaintenanceToken(const RtcMaintenanceToken& token);
void clearMaintenanceToken(RtcMaintenanceToken& token);

}  // namespace r2mote

extern "C" const r2mote::R2MoteImageSentinel g_r2mote_image_sentinel;

