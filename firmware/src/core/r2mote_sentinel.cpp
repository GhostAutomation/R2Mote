#include "r2mote_sentinel.h"

#include <algorithm>
#include <cstring>

#ifndef R2MOTE_FW_VERSION
#define R2MOTE_FW_VERSION "0.1.0"
#endif

#ifndef R2MOTE_FLASH_MB
#define R2MOTE_FLASH_MB 4
#endif

#if defined(R2MOTE_ENABLE_RUMBLE) && (R2MOTE_ENABLE_RUMBLE != 0)
#define R2MOTE_SENTINEL_FLAGS 0x01u
#else
#define R2MOTE_SENTINEL_FLAGS 0x00u
#endif

#if defined(R2MOTE_ROLE_RX)
#define R2MOTE_SENTINEL_ROLE_STR "R2MOTE_RX"
#else
#define R2MOTE_SENTINEL_ROLE_STR "R2MOTE_LITE"
#endif

#if defined(ESP_PLATFORM)
#define R2MOTE_CUSTOM_DESC_ATTR __attribute__((section(".rodata_custom_desc"), used, aligned(4)))
#else
#define R2MOTE_CUSTOM_DESC_ATTR
#endif

// Placed at byte offset 0x0 of .rodata_custom_desc -> offset 0x120 (288) of firmware.bin
extern "C" const R2MOTE_CUSTOM_DESC_ATTR r2mote::R2MoteImageSentinel g_r2mote_image_sentinel = {
    r2mote::kR2MoteSentinelMagic,
    r2mote::kR2MoteSentinelVersion,
    static_cast<uint16_t>(sizeof(r2mote::R2MoteImageSentinel)),
    R2MOTE_SENTINEL_ROLE_STR,
    R2MOTE_FW_VERSION,
    static_cast<uint8_t>(R2MOTE_FLASH_MB),
    static_cast<uint8_t>(R2MOTE_SENTINEL_FLAGS),
    {0}
};

namespace r2mote {

const char* otaSentinelStatusString(OtaSentinelStatus status) {
    switch (status) {
        case OtaSentinelStatus::NeedMoreBytes:
            return "need_more_bytes";
        case OtaSentinelStatus::Valid:
            return "valid";
        case OtaSentinelStatus::BadEspImageHeader:
            return "bad_esp_image_header";
        case OtaSentinelStatus::BadSentinelMagic:
            return "bad_sentinel_magic";
        case OtaSentinelStatus::RoleMismatch:
            return "role_mismatch";
        case OtaSentinelStatus::TruncatedImage:
            return "truncated_image";
    }
    return "unknown";
}

OtaSentinelStreamValidator::OtaSentinelStreamValidator(const char* expected_role)
    : expected_role_(expected_role) {
    reset();
}

void OtaSentinelStreamValidator::reset() {
    std::memset(header_buf_, 0, sizeof(header_buf_));
    buffered_len_ = 0;
    total_seen_ = 0;
    status_ = OtaSentinelStatus::NeedMoreBytes;
    std::memset(&parsed_, 0, sizeof(parsed_));
}

OtaSentinelStatus OtaSentinelStreamValidator::feed(const uint8_t* chunk, size_t len) {
    if (status_ != OtaSentinelStatus::NeedMoreBytes) {
        if (status_ == OtaSentinelStatus::Valid) {
            total_seen_ += len;
        }
        return status_;
    }
    if (chunk == nullptr || len == 0) {
        return status_;
    }

    total_seen_ += len;
    if (buffered_len_ < kR2MoteSentinelWindowEnd) {
        const size_t needed = kR2MoteSentinelWindowEnd - buffered_len_;
        const size_t to_copy = std::min(needed, len);
        std::memcpy(header_buf_ + buffered_len_, chunk, to_copy);
        buffered_len_ += to_copy;
    }

    // Immediate byte-0 sanity check even on 1-byte chunks
    if (buffered_len_ >= 1 && header_buf_[0] != kEspImageHeaderMagic) {
        status_ = OtaSentinelStatus::BadEspImageHeader;
        return status_;
    }

    if (buffered_len_ >= kR2MoteSentinelWindowEnd) {
        status_ = validateBufferedHeader();
    }
    return status_;
}

OtaSentinelStatus OtaSentinelStreamValidator::finishStream() const {
    if (status_ == OtaSentinelStatus::NeedMoreBytes) {
        return OtaSentinelStatus::TruncatedImage;
    }
    return status_;
}

OtaSentinelStatus OtaSentinelStreamValidator::validateBufferedHeader() {
    if (header_buf_[0] != kEspImageHeaderMagic) {
        return OtaSentinelStatus::BadEspImageHeader;
    }

    uint32_t app_desc_magic = 0;
    std::memcpy(&app_desc_magic, header_buf_ + 0x20u, sizeof(uint32_t));
    if (app_desc_magic != kEspAppDescMagic) {
        return OtaSentinelStatus::BadEspImageHeader;
    }

    std::memcpy(&parsed_, header_buf_ + kR2MoteSentinelOffset, sizeof(R2MoteImageSentinel));
    parsed_.role[sizeof(parsed_.role) - 1] = '\0';
    parsed_.fw_version[sizeof(parsed_.fw_version) - 1] = '\0';

    if (parsed_.magic != kR2MoteSentinelMagic) {
        return OtaSentinelStatus::BadSentinelMagic;
    }

    if (expected_role_ != nullptr && std::strcmp(parsed_.role, expected_role_) != 0) {
        return OtaSentinelStatus::RoleMismatch;
    }

    return OtaSentinelStatus::Valid;
}

RtcMaintenanceToken makeMaintenanceToken(MaintenanceEntryReason reason) {
    RtcMaintenanceToken tok{};
    tok.magic_hi = kRtcMaintMagicHi;
    tok.magic_lo = kRtcMaintMagicLo;
    tok.reason_code = static_cast<uint32_t>(reason);
    tok.checksum_xor = tok.magic_hi ^ tok.magic_lo ^ tok.reason_code ^ kRtcMaintXorSalt;
    return tok;
}

bool isValidMaintenanceToken(const RtcMaintenanceToken& token) {
    if (token.magic_hi != kRtcMaintMagicHi || token.magic_lo != kRtcMaintMagicLo) {
        return false;
    }
    if (token.reason_code == 0 || token.reason_code > 2) {
        return false;
    }
    const uint32_t expected_xor =
        token.magic_hi ^ token.magic_lo ^ token.reason_code ^ kRtcMaintXorSalt;
    return token.checksum_xor == expected_xor;
}

void clearMaintenanceToken(RtcMaintenanceToken& token) {
    std::memset(&token, 0, sizeof(token));
}

}  // namespace r2mote
