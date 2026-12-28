#pragma once

#include <cstddef>
#include <cstdint>

#include "r2mote_nvs.h"
#include "r2mote_types.h"

// Framed WebSerial Line Protocol ("R2MOTE:<json>[@XX]\r\n") & Shared HTTP JSON Codec
// Authoritative Reference: ADR 0003 & GitHub Issue #13 / #17
// Zero dynamic heap allocation; shared identically between UART0 WebSerial, esp_http_server, and [env:native].

namespace r2mote {

constexpr const char kWebSerialFramePrefix[] = "R2MOTE:";
constexpr size_t kWebSerialMaxLineLen        = 1536u;
constexpr size_t kProtocolJsonBufSize        = 1536u;

enum class ProtocolAction : uint8_t {
    None                 = 0,
    SaveConfig           = 1,
    EnterMaintenance     = 2,
    EnterElrsPassthrough = 3,
    TriggerElrsWifi      = 4,
    RebootNormal         = 5,
    TestRumble           = 6,
};

struct ProtocolDispatchContext {
    FirmwareInfoSnapshot info{};
    R2MoteConfig current_config{};
    SystemHealthState status{};
};

struct ProtocolDispatchResult {
    bool handled = false;            // false if line did not start with "R2MOTE:" (e.g. boot/log noise)
    bool ok = false;
    ProtocolAction action = ProtocolAction::None;
    R2MoteConfig updated_config{};   // Valid when action == SaveConfig
    uint8_t rumble_weak = 180;       // Valid when action == TestRumble
    uint8_t rumble_strong = 180;     // Valid when action == TestRumble
    uint16_t rumble_duration_ms = 200;
    char response_json[kProtocolJsonBufSize] = {};
    char framed_line[kProtocolJsonBufSize + 24] = {};  // "R2MOTE:<json>@XX\r\n"
};

// Wraps raw JSON object string into "R2MOTE:<json>@XX\r\n" using uppercase CRC-8/DVB-S2 (poly 0xD5).
bool formatWebSerialFrame(const char* json_payload, char* out_buf, size_t out_cap);

// Unwraps a single line:
//   - Returns false with *is_r2mote_frame = false if line does not begin with "R2MOTE:".
//   - Returns false with *is_r2mote_frame = true and *crc_mismatch = true if "@XX" fails CRC-8/DVB-S2.
//   - Returns true and copies clean JSON payload into out_json when valid (with or without @XX).
bool unwrapWebSerialFrame(const char* raw_line,
                          char* out_json,
                          size_t out_cap,
                          bool* is_r2mote_frame,
                          bool* crc_mismatch);

// Shared JSON serializers (used by both WebSerial and HTTP /api/info, /api/config, /api/status)
size_t serializeInfoJson(const FirmwareInfoSnapshot& info,
                         char* out,
                         size_t cap,
                         const char* cmd_echo = nullptr,
                         int32_t req_id = -1);

size_t serializeConfigObjectJson(const R2MoteConfig& cfg, char* out, size_t cap);

size_t serializeConfigEnvelopeJson(const R2MoteConfig& cfg,
                                   char* out,
                                   size_t cap,
                                   const char* cmd_echo = nullptr,
                                   int32_t req_id = -1);

size_t serializeStatusJson(const SystemHealthState& st,
                           char* out,
                           size_t cap,
                           const char* cmd_echo = nullptr,
                           int32_t req_id = -1);

// Parses full or partial JSON config patch (either flat `{ "can_kbps": 500 }` or nested
// `{ "config": { "can_kbps": 500 } }`) onto a copy of base_cfg and validates ranges.
ConfigValidationResult applyJsonConfigPatch(const char* json,
                                            const R2MoteConfig& base_cfg,
                                            R2MoteConfig* out_cfg);

// Parses optional TEST_RUMBLE / POST /api/rumble/test JSON payload (defaults: weak=180, strong=180, duration_ms=200).
ConfigValidationResult parseTestRumbleJson(const char* json,
                                           uint8_t* out_weak,
                                           uint8_t* out_strong,
                                           uint16_t* out_duration_ms);

// Dispatches a single incoming UART0 line (ignores non-"R2MOTE:" lines cleanly).
void dispatchWebSerialLine(const char* raw_line,
                           const ProtocolDispatchContext& ctx,
                           ProtocolDispatchResult* out_result);

}  // namespace r2mote
