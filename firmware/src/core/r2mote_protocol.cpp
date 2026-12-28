#include "r2mote_protocol.h"

#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "r2mote_crsf_frames.h"
#include "r2mote_gamepad.h"

namespace r2mote {

namespace {

int hexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

const char* operatingModeString(OperatingMode m) {
    switch (m) {
        case OperatingMode::Normal:
            return "normal";
        case OperatingMode::Maintenance:
            return "maintenance";
        case OperatingMode::ElrsPassthrough:
            return "elrs_passthrough";
    }
    return "normal";
}

// Appends JSON-escaped string (including surrounding quotes) into buffer
void appendJsonEscapedString(char* buf, size_t cap, size_t* pos, const char* s) {
    auto put = [&](char c) {
        if (*pos + 1 < cap) {
            buf[*pos] = c;
            ++(*pos);
            buf[*pos] = '\0';
        }
    };
    put('"');
    if (s != nullptr) {
        for (const char* p = s; *p != '\0'; ++p) {
            const unsigned char uc = static_cast<unsigned char>(*p);
            switch (uc) {
                case '"':  put('\\'); put('"'); break;
                case '\\': put('\\'); put('\\'); break;
                case '\b': put('\\'); put('b'); break;
                case '\f': put('\\'); put('f'); break;
                case '\n': put('\\'); put('n'); break;
                case '\r': put('\\'); put('r'); break;
                case '\t': put('\\'); put('t'); break;
                default:
                    if (uc < 0x20u) {
                        char esc[7];
                        std::snprintf(esc, sizeof(esc), "\\u%04X", static_cast<unsigned>(uc));
                        for (int i = 0; esc[i] != '\0'; ++i) put(esc[i]);
                    } else {
                        put(static_cast<char>(uc));
                    }
                    break;
            }
        }
    }
    put('"');
}

void appendFmt(char* buf, size_t cap, size_t* pos, const char* fmt, ...)
    __attribute__((format(printf, 4, 5)));

void appendFmt(char* buf, size_t cap, size_t* pos, const char* fmt, ...) {
    if (*pos >= cap) {
        return;
    }
    va_list args;
    va_start(args, fmt);
    const int n = std::vsnprintf(buf + *pos, cap - *pos, fmt, args);
    va_end(args);
    if (n > 0) {
        const size_t adv = static_cast<size_t>(n);
        *pos = (*pos + adv < cap) ? (*pos + adv) : (cap - 1);
    }
}

// Lightweight zero-heap RFC 8259 JSON scanner for flat & 1-level nested objects
struct JsonCursor {
    const char* p;
    const char* end;

    void skipWs() {
        while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) {
            ++p;
        }
    }

    bool parseString(char* out, size_t out_cap) {
        skipWs();
        if (p >= end || *p != '"') {
            return false;
        }
        ++p;
        size_t w = 0;
        while (p < end) {
            char c = *p++;
            if (c == '"') {
                if (out != nullptr && out_cap > 0) {
                    out[w] = '\0';
                }
                return true;
            }
            if (c == '\\') {
                if (p >= end) return false;
                char esc = *p++;
                switch (esc) {
                    case '"':  c = '"'; break;
                    case '\\': c = '\\'; break;
                    case '/':  c = '/'; break;
                    case 'b':  c = '\b'; break;
                    case 'f':  c = '\f'; break;
                    case 'n':  c = '\n'; break;
                    case 'r':  c = '\r'; break;
                    case 't':  c = '\t'; break;
                    case 'u': {
                        if (end - p < 4) return false;
                        int h0 = hexDigit(p[0]);
                        int h1 = hexDigit(p[1]);
                        int h2 = hexDigit(p[2]);
                        int h3 = hexDigit(p[3]);
                        if (h0 < 0 || h1 < 0 || h2 < 0 || h3 < 0) return false;
                        uint32_t cp = static_cast<uint32_t>((h0 << 12) | (h1 << 8) | (h2 << 4) | h3);
                        p += 4;
                        c = (cp <= 0x7Fu) ? static_cast<char>(cp) : '?';
                        break;
                    }
                    default:
                        return false;
                }
            }
            if (out != nullptr && out_cap > 0) {
                if (w + 1 >= out_cap) {
                    return false;  // String exceeds destination capacity
                }
                out[w++] = c;
            }
        }
        return false;
    }

    bool parseInt64(int64_t* out_val) {
        skipWs();
        if (p >= end) return false;
        if (end - p >= 4 && std::strncmp(p, "true", 4) == 0 &&
            (end - p == 4 || (!std::isalnum(static_cast<unsigned char>(p[4])) && p[4] != '_'))) {
            p += 4;
            *out_val = 1;
            return true;
        }
        if (end - p >= 5 && std::strncmp(p, "false", 5) == 0 &&
            (end - p == 5 || (!std::isalnum(static_cast<unsigned char>(p[5])) && p[5] != '_'))) {
            p += 5;
            *out_val = 0;
            return true;
        }
        const char* start = p;
        if (*p == '-') ++p;
        if (p >= end || !std::isdigit(static_cast<unsigned char>(*p))) {
            p = start;
            return false;
        }
        char num_buf[24] = {};
        size_t i = 0;
        p = start;
        if (*p == '-') {
            num_buf[i++] = *p++;
        }
        while (p < end && std::isdigit(static_cast<unsigned char>(*p))) {
            if (i + 1 >= sizeof(num_buf)) return false;
            num_buf[i++] = *p++;
        }
        // Reject fractional numbers for integer config fields
        if (p < end && (*p == '.' || *p == 'e' || *p == 'E')) {
            return false;
        }
        num_buf[i] = '\0';
        char* endptr = nullptr;
        *out_val = std::strtoll(num_buf, &endptr, 10);
        return endptr != nullptr && *endptr == '\0';
    }

    bool skipValue() {
        skipWs();
        if (p >= end) return false;
        if (*p == '"') {
            return parseString(nullptr, 0);
        }
        if (*p == '{' || *p == '[') {
            const char open = *p;
            const char close = (open == '{') ? '}' : ']';
            int depth = 0;
            while (p < end) {
                if (*p == '"') {
                    if (!parseString(nullptr, 0)) return false;
                    continue;
                }
                if (*p == open) ++depth;
                else if (*p == close) {
                    --depth;
                    if (depth == 0) {
                        ++p;
                        return true;
                    }
                }
                ++p;
            }
            return false;
        }
        // Primitive literal/number
        const char* start = p;
        while (p < end && *p != ',' && *p != '}' && *p != ']' &&
               *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') {
            ++p;
        }
        return p > start;
    }
};

ConfigValidationResult applyConfigField(const char* key, JsonCursor* cur, R2MoteConfig* cfg) {
    auto parseU8 = [&](const char* field_name, uint8_t* dst) -> ConfigValidationResult {
        int64_t v = 0;
        if (!cur->parseInt64(&v) || v < 0 || v > 255) {
            return {false, field_name, "expected integer in 0..255"};
        }
        *dst = static_cast<uint8_t>(v);
        return {true, nullptr, nullptr};
    };

    auto parseU16 = [&](const char* field_name, uint16_t* dst) -> ConfigValidationResult {
        int64_t v = 0;
        if (!cur->parseInt64(&v) || v < 0 || v > 65535) {
            return {false, field_name, "expected integer in 0..65535"};
        }
        *dst = static_cast<uint16_t>(v);
        return {true, nullptr, nullptr};
    };

    if (std::strcmp(key, NvsKeys::kSchemaVer) == 0) return parseU16(NvsKeys::kSchemaVer, &cfg->schema_ver);
    if (std::strcmp(key, NvsKeys::kDispType) == 0) return parseU8(NvsKeys::kDispType, &cfg->disp_type);
    if (std::strcmp(key, NvsKeys::kDispRot) == 0) return parseU8(NvsKeys::kDispRot, &cfg->disp_rot);
    if (std::strcmp(key, NvsKeys::kDispBright) == 0) return parseU8(NvsKeys::kDispBright, &cfg->disp_bright);
    if (std::strcmp(key, NvsKeys::kDispSleepS) == 0) return parseU16(NvsKeys::kDispSleepS, &cfg->disp_sleep_s);
    if (std::strcmp(key, NvsKeys::kOsdCycleS) == 0) return parseU8(NvsKeys::kOsdCycleS, &cfg->osd_cycle_s);
    if (std::strcmp(key, NvsKeys::kTelemRatio) == 0) return parseU8(NvsKeys::kTelemRatio, &cfg->telem_ratio);
    if (std::strcmp(key, NvsKeys::kTxPwrMw) == 0) return parseU16(NvsKeys::kTxPwrMw, &cfg->tx_pwr_mw);
    if (std::strcmp(key, NvsKeys::kDeadzonePct) == 0) return parseU8(NvsKeys::kDeadzonePct, &cfg->deadzone_pct);
    if (std::strcmp(key, NvsKeys::kAxisInvMask) == 0) return parseU8(NvsKeys::kAxisInvMask, &cfg->axis_inv_mask);
    if (std::strcmp(key, NvsKeys::kLockEnabled) == 0) return parseU8(NvsKeys::kLockEnabled, &cfg->lock_enabled);
    if (std::strcmp(key, NvsKeys::kRumbleEn) == 0) return parseU8(NvsKeys::kRumbleEn, &cfg->rumble_en);
    if (std::strcmp(key, NvsKeys::kRmbReady) == 0) return parseU8(NvsKeys::kRmbReady, &cfg->rmb_ready);
    if (std::strcmp(key, NvsKeys::kRmbFailsafe) == 0) return parseU8(NvsKeys::kRmbFailsafe, &cfg->rmb_failsafe);
    if (std::strcmp(key, NvsKeys::kRmbDroidAlm) == 0) return parseU8(NvsKeys::kRmbDroidAlm, &cfg->rmb_droid_alm);
    if (std::strcmp(key, NvsKeys::kRmbOpBat) == 0) return parseU8(NvsKeys::kRmbOpBat, &cfg->rmb_op_bat);
    if (std::strcmp(key, NvsKeys::kRmbNotify) == 0) return parseU8(NvsKeys::kRmbNotify, &cfg->rmb_notify);
    if (std::strcmp(key, NvsKeys::kCanKbps) == 0) return parseU16(NvsKeys::kCanKbps, &cfg->can_kbps);
    if (std::strcmp(key, NvsKeys::kCanRateHz) == 0) return parseU8(NvsKeys::kCanRateHz, &cfg->can_rate_hz);
    if (std::strcmp(key, NvsKeys::kFsTimeoutMs) == 0) return parseU16(NvsKeys::kFsTimeoutMs, &cfg->fs_timeout_ms);
    if (std::strcmp(key, NvsKeys::kSerialMode) == 0) return parseU8(NvsKeys::kSerialMode, &cfg->serial_mode);
    if (std::strcmp(key, NvsKeys::kPwmEnMask) == 0) return parseU8(NvsKeys::kPwmEnMask, &cfg->pwm_en_mask);
    if (std::strcmp(key, NvsKeys::kWifiMode) == 0) return parseU8(NvsKeys::kWifiMode, &cfg->wifi_mode);

    if (std::strcmp(key, NvsKeys::kPairedMac) == 0) {
        cur->skipWs();
        if (cur->p < cur->end && *cur->p == '"') {
            char mac_str[24] = {};
            if (!cur->parseString(mac_str, sizeof(mac_str)) ||
                !parseMacColonHex(mac_str, cfg->paired_mac)) {
                return {false, NvsKeys::kPairedMac, "expected MAC string AA:BB:CC:DD:EE:FF"};
            }
            return {true, nullptr, nullptr};
        }
        if (cur->p < cur->end && *cur->p == '[') {
            ++cur->p;
            uint8_t tmp[6] = {};
            for (int i = 0; i < 6; ++i) {
                int64_t b = 0;
                if (!cur->parseInt64(&b) || b < 0 || b > 255) {
                    return {false, NvsKeys::kPairedMac, "expected 6 byte integers 0..255"};
                }
                tmp[i] = static_cast<uint8_t>(b);
                cur->skipWs();
                if (i < 5) {
                    if (cur->p >= cur->end || *cur->p != ',') {
                        return {false, NvsKeys::kPairedMac, "expected 6 elements in MAC array"};
                    }
                    ++cur->p;
                }
            }
            cur->skipWs();
            if (cur->p >= cur->end || *cur->p != ']') {
                return {false, NvsKeys::kPairedMac, "expected closing ] on MAC array"};
            }
            ++cur->p;
            std::memcpy(cfg->paired_mac, tmp, 6);
            return {true, nullptr, nullptr};
        }
        return {false, NvsKeys::kPairedMac, "expected MAC string or 6-byte array"};
    }

    if (std::strcmp(key, NvsKeys::kWifiSsid) == 0) {
        if (!cur->parseString(cfg->wifi_ssid, sizeof(cfg->wifi_ssid))) {
            return {false, NvsKeys::kWifiSsid, "expected string <= 32 chars"};
        }
        return {true, nullptr, nullptr};
    }

    if (std::strcmp(key, NvsKeys::kWifiPass) == 0) {
        if (!cur->parseString(cfg->wifi_pass, sizeof(cfg->wifi_pass))) {
            return {false, NvsKeys::kWifiPass, "expected string <= 63 chars"};
        }
        return {true, nullptr, nullptr};
    }

    // Unknown/envelope metadata key ("cmd", "id", "req_id") — skip cleanly
    if (!cur->skipValue()) {
        return {false, "json", "malformed JSON value"};
    }
    return {true, nullptr, nullptr};
}

ConfigValidationResult parseConfigObjectBody(JsonCursor* cur, R2MoteConfig* cfg) {
    cur->skipWs();
    if (cur->p >= cur->end || *cur->p != '{') {
        return {false, "json", "expected JSON object"};
    }
    ++cur->p;
    cur->skipWs();
    if (cur->p < cur->end && *cur->p == '}') {
        ++cur->p;
        return validateConfig(*cfg);
    }

    while (cur->p < cur->end) {
        char key[32] = {};
        if (!cur->parseString(key, sizeof(key))) {
            return {false, "json", "expected object property string"};
        }
        cur->skipWs();
        if (cur->p >= cur->end || *cur->p != ':') {
            return {false, "json", "expected ':' after property name"};
        }
        ++cur->p;

        if (std::strcmp(key, "config") == 0) {
            ConfigValidationResult sub = parseConfigObjectBody(cur, cfg);
            if (!sub.ok) return sub;
        } else {
            ConfigValidationResult res = applyConfigField(key, cur, cfg);
            if (!res.ok) return res;
        }

        cur->skipWs();
        if (cur->p < cur->end && *cur->p == ',') {
            ++cur->p;
            continue;
        }
        if (cur->p < cur->end && *cur->p == '}') {
            ++cur->p;
            return validateConfig(*cfg);
        }
        return {false, "json", "expected ',' or '}'"};
    }
    return {false, "json", "unterminated JSON object"};
}

bool extractTopLevelCmdAndId(const char* json,
                             char* out_cmd,
                             size_t cmd_cap,
                             int32_t* out_id,
                             bool* out_force) {
    JsonCursor cur{json, json + std::strlen(json)};
    cur.skipWs();
    if (cur.p >= cur.end || *cur.p != '{') return false;
    ++cur.p;
    out_cmd[0] = '\0';
    *out_id = -1;
    if (out_force) *out_force = false;

    cur.skipWs();
    if (cur.p < cur.end && *cur.p == '}') return true;

    while (cur.p < cur.end) {
        char key[32] = {};
        if (!cur.parseString(key, sizeof(key))) return false;
        cur.skipWs();
        if (cur.p >= cur.end || *cur.p != ':') return false;
        ++cur.p;

        if (std::strcmp(key, "cmd") == 0) {
            if (!cur.parseString(out_cmd, cmd_cap)) return false;
        } else if (std::strcmp(key, "id") == 0 || std::strcmp(key, "req_id") == 0) {
            int64_t v = -1;
            if (!cur.parseInt64(&v)) return false;
            *out_id = static_cast<int32_t>(v);
        } else if (std::strcmp(key, "force") == 0 && out_force != nullptr) {
            int64_t v = 0;
            if (!cur.parseInt64(&v)) return false;
            *out_force = (v != 0);
        } else {
            if (!cur.skipValue()) return false;
        }

        cur.skipWs();
        if (cur.p < cur.end && *cur.p == ',') {
            ++cur.p;
            continue;
        }
        if (cur.p < cur.end && *cur.p == '}') {
            ++cur.p;
            return true;
        }
        return false;
    }
    return false;
}

void writeErrorResult(const char* cmd_echo,
                      int32_t req_id,
                      const char* error_code,
                      const char* field,
                      const char* detail,
                      ProtocolDispatchResult* out) {
    out->ok = false;
    size_t pos = 0;
    out->response_json[0] = '\0';
    appendFmt(out->response_json, sizeof(out->response_json), &pos, "{\"ok\":false");
    if (cmd_echo != nullptr && cmd_echo[0] != '\0') {
        appendFmt(out->response_json, sizeof(out->response_json), &pos, ",\"cmd\":");
        appendJsonEscapedString(out->response_json, sizeof(out->response_json), &pos, cmd_echo);
    }
    if (req_id >= 0) {
        appendFmt(out->response_json, sizeof(out->response_json), &pos, ",\"id\":%d", static_cast<int>(req_id));
    }
    appendFmt(out->response_json, sizeof(out->response_json), &pos, ",\"error\":");
    appendJsonEscapedString(out->response_json, sizeof(out->response_json), &pos, error_code);
    if (field != nullptr) {
        appendFmt(out->response_json, sizeof(out->response_json), &pos, ",\"field\":");
        appendJsonEscapedString(out->response_json, sizeof(out->response_json), &pos, field);
    }
    if (detail != nullptr) {
        appendFmt(out->response_json, sizeof(out->response_json), &pos, ",\"detail\":");
        appendJsonEscapedString(out->response_json, sizeof(out->response_json), &pos, detail);
    }
    appendFmt(out->response_json, sizeof(out->response_json), &pos, "}");
    formatWebSerialFrame(out->response_json, out->framed_line, sizeof(out->framed_line));
}

}  // namespace

bool formatWebSerialFrame(const char* json_payload, char* out_buf, size_t out_cap) {
    if (json_payload == nullptr || out_buf == nullptr || out_cap == 0) {
        return false;
    }
    const size_t json_len = std::strlen(json_payload);
    const uint8_t crc = crc8DvbS2(reinterpret_cast<const uint8_t*>(json_payload), json_len);
    const int n = std::snprintf(out_buf, out_cap, "%s%s@%02X\r\n",
                                kWebSerialFramePrefix, json_payload, static_cast<unsigned>(crc));
    return (n > 0) && (static_cast<size_t>(n) < out_cap);
}

bool unwrapWebSerialFrame(const char* raw_line,
                          char* out_json,
                          size_t out_cap,
                          bool* is_r2mote_frame,
                          bool* crc_mismatch) {
    if (is_r2mote_frame) *is_r2mote_frame = false;
    if (crc_mismatch) *crc_mismatch = false;
    if (raw_line == nullptr || out_json == nullptr || out_cap == 0) {
        return false;
    }

    // Trim leading whitespace before prefix check? Only spaces/tabs, never boot log prefixes
    while (*raw_line == ' ' || *raw_line == '\t') {
        ++raw_line;
    }

    const size_t prefix_len = sizeof(kWebSerialFramePrefix) - 1;
    if (std::strncmp(raw_line, kWebSerialFramePrefix, prefix_len) != 0) {
        return false;
    }
    if (is_r2mote_frame) *is_r2mote_frame = true;

    const char* body = raw_line + prefix_len;
    size_t body_len = std::strlen(body);
    while (body_len > 0 && (body[body_len - 1] == '\r' || body[body_len - 1] == '\n' ||
                            body[body_len - 1] == ' ' || body[body_len - 1] == '\t')) {
        --body_len;
    }

    // Check optional @XX CRC8 suffix after closing '}'
    if (body_len >= 4 && body[body_len - 3] == '@') {
        const int hi = hexDigit(body[body_len - 2]);
        const int lo = hexDigit(body[body_len - 1]);
        if (hi < 0 || lo < 0) {
            if (crc_mismatch) *crc_mismatch = true;
            return false;
        }
        const uint8_t expected_crc = static_cast<uint8_t>((hi << 4) | lo);
        body_len -= 3;
        const uint8_t actual_crc = crc8DvbS2(reinterpret_cast<const uint8_t*>(body), body_len);
        if (actual_crc != expected_crc) {
            if (crc_mismatch) *crc_mismatch = true;
            return false;
        }
    }

    if (body_len == 0 || body_len + 1 > out_cap) {
        return false;
    }
    std::memcpy(out_json, body, body_len);
    out_json[body_len] = '\0';
    return true;
}

size_t serializeInfoJson(const FirmwareInfoSnapshot& info,
                         char* out,
                         size_t cap,
                         const char* cmd_echo,
                         int32_t req_id) {
    char mac_str[18] = {};
    formatMacColonHex(info.mac, mac_str);

    size_t pos = 0;
    out[0] = '\0';
    appendFmt(out, cap, &pos, "{\"ok\":true");
    if (cmd_echo != nullptr && cmd_echo[0] != '\0') {
        appendFmt(out, cap, &pos, ",\"cmd\":");
        appendJsonEscapedString(out, cap, &pos, cmd_echo);
    }
    if (req_id >= 0) {
        appendFmt(out, cap, &pos, ",\"id\":%d", static_cast<int>(req_id));
    }
    appendFmt(out, cap, &pos,
              ",\"role\":\"%s\",\"flash_mb\":%u,\"fw_version\":",
              roleSentinelName(info.role),
              static_cast<unsigned>(info.flash_mb));
    appendJsonEscapedString(out, cap, &pos, info.fw_version);
    appendFmt(out, cap, &pos,
              ",\"nvs_offset\":%u,\"nvs_size\":%u,\"running_partition\":",
              static_cast<unsigned>(kNvsPartitionOffset),
              static_cast<unsigned>(kNvsPartitionSizeBytes));
    appendJsonEscapedString(out, cap, &pos, info.running_partition);
    appendFmt(out, cap, &pos,
              ",\"running_partition_addr\":%u,\"running_partition_size\":%u,\"next_ota_partition\":",
              static_cast<unsigned>(info.running_partition_addr),
              static_cast<unsigned>(info.running_partition_size));
    appendJsonEscapedString(out, cap, &pos, info.next_ota_partition);
    appendFmt(out, cap, &pos,
              ",\"mac\":\"%s\",\"hostname\":\"%s.local\",\"sentinel_magic\":\"0x%08X\""
              ",\"mode\":\"%s\",\"reset_reason\":%u,\"uptime_ms\":%u}",
              mac_str,
              roleMdnsHostname(info.role),
              static_cast<unsigned>(info.sentinel_magic),
              operatingModeString(info.mode),
              static_cast<unsigned>(info.reset_reason_code),
              static_cast<unsigned>(info.uptime_ms));
    return pos;
}

size_t serializeConfigObjectJson(const R2MoteConfig& cfg, char* out, size_t cap) {
    char mac_str[18] = {};
    formatMacColonHex(cfg.paired_mac, mac_str);

    size_t pos = 0;
    out[0] = '\0';
    appendFmt(out, cap, &pos,
              "{\"schema_ver\":%u,\"disp_type\":%u,\"disp_rot\":%u,\"disp_bright\":%u"
              ",\"disp_sleep_s\":%u,\"osd_cycle_s\":%u,\"telem_ratio\":%u,\"tx_pwr_mw\":%u"
              ",\"deadzone_pct\":%u,\"axis_inv_mask\":%u,\"lock_enabled\":%u"
              ",\"paired_mac\":\"%s\",\"rumble_en\":%u,\"rmb_ready\":%u,\"rmb_failsafe\":%u"
              ",\"rmb_droid_alm\":%u,\"rmb_op_bat\":%u,\"rmb_notify\":%u"
              ",\"can_kbps\":%u,\"can_rate_hz\":%u,\"fs_timeout_ms\":%u"
              ",\"serial_mode\":%u,\"pwm_en_mask\":%u,\"wifi_mode\":%u,\"wifi_ssid\":",
              static_cast<unsigned>(cfg.schema_ver),
              static_cast<unsigned>(cfg.disp_type),
              static_cast<unsigned>(cfg.disp_rot),
              static_cast<unsigned>(cfg.disp_bright),
              static_cast<unsigned>(cfg.disp_sleep_s),
              static_cast<unsigned>(cfg.osd_cycle_s),
              static_cast<unsigned>(cfg.telem_ratio),
              static_cast<unsigned>(cfg.tx_pwr_mw),
              static_cast<unsigned>(cfg.deadzone_pct),
              static_cast<unsigned>(cfg.axis_inv_mask),
              static_cast<unsigned>(cfg.lock_enabled),
              mac_str,
              static_cast<unsigned>(cfg.rumble_en),
              static_cast<unsigned>(cfg.rmb_ready),
              static_cast<unsigned>(cfg.rmb_failsafe),
              static_cast<unsigned>(cfg.rmb_droid_alm),
              static_cast<unsigned>(cfg.rmb_op_bat),
              static_cast<unsigned>(cfg.rmb_notify),
              static_cast<unsigned>(cfg.can_kbps),
              static_cast<unsigned>(cfg.can_rate_hz),
              static_cast<unsigned>(cfg.fs_timeout_ms),
              static_cast<unsigned>(cfg.serial_mode),
              static_cast<unsigned>(cfg.pwm_en_mask),
              static_cast<unsigned>(cfg.wifi_mode));
    appendJsonEscapedString(out, cap, &pos, cfg.wifi_ssid);
    appendFmt(out, cap, &pos, ",\"wifi_pass\":");
    appendJsonEscapedString(out, cap, &pos, cfg.wifi_pass);
    appendFmt(out, cap, &pos, "}");
    return pos;
}

size_t serializeConfigEnvelopeJson(const R2MoteConfig& cfg,
                                   char* out,
                                   size_t cap,
                                   const char* cmd_echo,
                                   int32_t req_id) {
    size_t pos = 0;
    out[0] = '\0';
    appendFmt(out, cap, &pos, "{\"ok\":true");
    if (cmd_echo != nullptr && cmd_echo[0] != '\0') {
        appendFmt(out, cap, &pos, ",\"cmd\":");
        appendJsonEscapedString(out, cap, &pos, cmd_echo);
    }
    if (req_id >= 0) {
        appendFmt(out, cap, &pos, ",\"id\":%d", static_cast<int>(req_id));
    }
    appendFmt(out, cap, &pos, ",\"config\":");
    char cfg_buf[1152] = {};
    serializeConfigObjectJson(cfg, cfg_buf, sizeof(cfg_buf));
    appendFmt(out, cap, &pos, "%s}", cfg_buf);
    return pos;
}

size_t serializeStatusJson(const SystemHealthState& st,
                           char* out,
                           size_t cap,
                           const char* cmd_echo,
                           int32_t req_id) {
    size_t pos = 0;
    out[0] = '\0';
    appendFmt(out, cap, &pos, "{\"ok\":true");
    if (cmd_echo != nullptr && cmd_echo[0] != '\0') {
        appendFmt(out, cap, &pos, ",\"cmd\":");
        appendJsonEscapedString(out, cap, &pos, cmd_echo);
    }
    if (req_id >= 0) {
        appendFmt(out, cap, &pos, ",\"id\":%d", static_cast<int>(req_id));
    }

    const uint16_t vbat_mv = (st.role == BoardRole::Lite) ? st.power_rail_mv : 0;
    const uint16_t rx_vin_mv =
        (st.role == BoardRole::Rx) ? st.power_rail_mv : st.telemetry.rx_vin_mv;
    const uint32_t gp_age_ms = st.gamepad.connected
                                   ? static_cast<uint32_t>(st.uptime_ms - st.gamepad.last_packet_ms)
                                   : 0u;
    const uint32_t telem_age_ms =
        (st.telemetry.last_update_ms != 0u && st.uptime_ms >= st.telemetry.last_update_ms)
            ? static_cast<uint32_t>(st.uptime_ms - st.telemetry.last_update_ms)
            : 0u;

    appendFmt(out, cap, &pos,
              ",\"role\":\"%s\",\"mode\":\"%s\",\"self_test_passed\":%s"
              ",\"nvs_ready\":%s,\"littlefs_ready\":%s,\"adc_ready\":%s"
              ",\"ota_pending_verify\":%s,\"ota_marked_valid\":%s"
              ",\"armed\":%s,\"failsafe_active\":%s,\"pairing_active\":%s"
              ",\"rf_linked\":%s,\"rf_lq_pct\":%u,\"rf_rssi_dbm\":%d"
              ",\"adc_pwr_mv\":%u,\"vbat_mv\":%u,\"vbat_pct\":%u,\"rx_vin_mv\":%u"
              ",\"btn_bind_wifi\":%s,\"btn_pair\":%s"
              ",\"free_heap_bytes\":%u,\"min_free_heap_bytes\":%u"
              ",\"littlefs_total_bytes\":%u,\"littlefs_used_bytes\":%u"
              ",\"maintenance_idle_remaining_ms\":%u,\"uptime_ms\":%u"
              ",\"gamepad\":{\"connected\":%s,\"armed\":%s,\"transport\":\"%s\""
              ",\"lx\":%d,\"ly\":%d,\"rx\":%d,\"ry\":%d"
              ",\"lt\":%u,\"rt\":%u,\"buttons\":%u,\"battery_pct\":%u,\"age_ms\":%u}"
              ",\"telemetry\":{\"online_boards_mask\":%u,\"status_flags\":%u"
              ",\"proto_ver\":%u,\"frame_seq\":%u,\"rx_vin_mv\":%u"
              ",\"battery_left\":{\"present\":%s,\"level\":%u,\"pct\":%u,\"mv\":%u}"
              ",\"battery_right\":{\"present\":%s,\"level\":%u,\"pct\":%u,\"mv\":%u}"
              ",\"battery_dome\":{\"present\":%s,\"level\":%u,\"pct\":%u,\"mv\":%u}"
              ",\"active_effect_id\":%u,\"fx_seq\":%u,\"rumble_cmd\":%u,\"rumble_seq\":%u"
              ",\"sound_playing\":%s,\"sound_seq\":%u,\"sound_bank\":%u,\"sound_track\":%u"
              ",\"custom_0\":%u,\"custom_1\":%u,\"flight_mode_label\":",
              roleSentinelName(st.role),
              operatingModeString(st.mode),
              st.self_test_passed ? "true" : "false",
              st.nvs_ready ? "true" : "false",
              st.littlefs_ready ? "true" : "false",
              st.adc_ready ? "true" : "false",
              st.ota_pending_verify ? "true" : "false",
              st.ota_marked_valid ? "true" : "false",
              st.armed ? "true" : "false",
              st.failsafe_active ? "true" : "false",
              st.pairing_active ? "true" : "false",
              st.rf_linked ? "true" : "false",
              static_cast<unsigned>(st.rf_lq_pct),
              static_cast<int>(st.rf_rssi_dbm),
              static_cast<unsigned>(st.power_rail_mv),
              static_cast<unsigned>(vbat_mv),
              static_cast<unsigned>(st.lite_battery_pct),
              static_cast<unsigned>(rx_vin_mv),
              st.btn_bind_wifi_pressed ? "true" : "false",
              st.btn_pair_pressed ? "true" : "false",
              static_cast<unsigned>(st.free_heap_bytes),
              static_cast<unsigned>(st.min_free_heap_bytes),
              static_cast<unsigned>(st.littlefs_total_bytes),
              static_cast<unsigned>(st.littlefs_used_bytes),
              static_cast<unsigned>(st.maintenance_idle_remaining_ms),
              static_cast<unsigned>(st.uptime_ms),
              st.gamepad.connected ? "true" : "false",
              st.gamepad.armed ? "true" : "false",
              gamepadTransportString(st.gamepad.transport),
              static_cast<int>(st.gamepad.lx),
              static_cast<int>(st.gamepad.ly),
              static_cast<int>(st.gamepad.rx),
              static_cast<int>(st.gamepad.ry),
              static_cast<unsigned>(st.gamepad.lt),
              static_cast<unsigned>(st.gamepad.rt),
              static_cast<unsigned>(st.gamepad.buttons),
              static_cast<unsigned>(st.gamepad.battery_pct),
              static_cast<unsigned>(gp_age_ms),
              static_cast<unsigned>(st.telemetry.online_boards_mask),
              static_cast<unsigned>(st.telemetry.status_flags),
              static_cast<unsigned>(st.telemetry.proto_ver),
              static_cast<unsigned>(st.telemetry.frame_seq),
              static_cast<unsigned>(rx_vin_mv),
              st.telemetry.battery_left.present ? "true" : "false",
              static_cast<unsigned>(st.telemetry.battery_left.level),
              static_cast<unsigned>(st.telemetry.battery_left.pct),
              static_cast<unsigned>(st.telemetry.battery_left.millivolts),
              st.telemetry.battery_right.present ? "true" : "false",
              static_cast<unsigned>(st.telemetry.battery_right.level),
              static_cast<unsigned>(st.telemetry.battery_right.pct),
              static_cast<unsigned>(st.telemetry.battery_right.millivolts),
              st.telemetry.battery_dome.present ? "true" : "false",
              static_cast<unsigned>(st.telemetry.battery_dome.level),
              static_cast<unsigned>(st.telemetry.battery_dome.pct),
              static_cast<unsigned>(st.telemetry.battery_dome.millivolts),
              static_cast<unsigned>(st.telemetry.active_effect_id),
              static_cast<unsigned>(st.telemetry.fx_seq),
              static_cast<unsigned>(static_cast<uint8_t>(st.telemetry.rumble_cmd)),
              static_cast<unsigned>(st.telemetry.rumble_seq),
              st.telemetry.sound_playing ? "true" : "false",
              static_cast<unsigned>(st.telemetry.sound_seq),
              static_cast<unsigned>(st.telemetry.sound_bank),
              static_cast<unsigned>(st.telemetry.sound_track),
              static_cast<unsigned>(st.telemetry.custom_0),
              static_cast<unsigned>(st.telemetry.custom_1));
    appendJsonEscapedString(out, cap, &pos, st.telemetry.flight_mode_label);
    appendFmt(out, cap, &pos, ",\"age_ms\":%u}}", static_cast<unsigned>(telem_age_ms));
    return pos;
}

ConfigValidationResult applyJsonConfigPatch(const char* json,
                                            const R2MoteConfig& base_cfg,
                                            R2MoteConfig* out_cfg) {
    if (json == nullptr || out_cfg == nullptr) {
        return {false, "json", "null input"};
    }
    *out_cfg = base_cfg;
    JsonCursor cur{json, json + std::strlen(json)};
    return parseConfigObjectBody(&cur, out_cfg);
}

ConfigValidationResult parseTestRumbleJson(const char* json,
                                           uint8_t* out_weak,
                                           uint8_t* out_strong,
                                           uint16_t* out_duration_ms) {
    if (out_weak == nullptr || out_strong == nullptr || out_duration_ms == nullptr) {
        return {false, "json", "null output pointer"};
    }

    uint8_t weak = 180u;
    uint8_t strong = 180u;
    uint16_t duration_ms = 200u;

    if (json == nullptr || json[0] == '\0') {
        *out_weak = weak;
        *out_strong = strong;
        *out_duration_ms = duration_ms;
        return {true, nullptr, nullptr};
    }

    JsonCursor cur{json, json + std::strlen(json)};
    cur.skipWs();
    if (cur.p >= cur.end || *cur.p != '{') {
        return {false, "json", "expected JSON object"};
    }
    ++cur.p;
    cur.skipWs();
    if (cur.p < cur.end && *cur.p == '}') {
        *out_weak = weak;
        *out_strong = strong;
        *out_duration_ms = duration_ms;
        return {true, nullptr, nullptr};
    }

    while (cur.p < cur.end) {
        char key[32] = {};
        if (!cur.parseString(key, sizeof(key))) {
            return {false, "json", "expected object property string"};
        }
        cur.skipWs();
        if (cur.p >= cur.end || *cur.p != ':') {
            return {false, "json", "expected ':' after property name"};
        }
        ++cur.p;

        if (std::strcmp(key, "weak") == 0) {
            int64_t v = 0;
            if (!cur.parseInt64(&v) || v < 0 || v > 255) {
                return {false, "weak", "expected integer in 0..255"};
            }
            weak = static_cast<uint8_t>(v);
        } else if (std::strcmp(key, "strong") == 0) {
            int64_t v = 0;
            if (!cur.parseInt64(&v) || v < 0 || v > 255) {
                return {false, "strong", "expected integer in 0..255"};
            }
            strong = static_cast<uint8_t>(v);
        } else if (std::strcmp(key, "duration_ms") == 0) {
            int64_t v = 0;
            if (!cur.parseInt64(&v) || v < 1 || v > 2000) {
                return {false, "duration_ms", "expected integer in 1..2000 ms"};
            }
            duration_ms = static_cast<uint16_t>(v);
        } else {
            if (!cur.skipValue()) {
                return {false, "json", "malformed JSON value"};
            }
        }

        cur.skipWs();
        if (cur.p < cur.end && *cur.p == ',') {
            ++cur.p;
            continue;
        }
        if (cur.p < cur.end && *cur.p == '}') {
            ++cur.p;
            *out_weak = weak;
            *out_strong = strong;
            *out_duration_ms = duration_ms;
            return {true, nullptr, nullptr};
        }
        return {false, "json", "expected ',' or '}'"};
    }
    return {false, "json", "unterminated JSON object"};
}

void dispatchWebSerialLine(const char* raw_line,
                           const ProtocolDispatchContext& ctx,
                           ProtocolDispatchResult* out_result) {
    if (out_result == nullptr) {
        return;
    }
    *out_result = ProtocolDispatchResult{};

    char json_buf[kWebSerialMaxLineLen] = {};
    bool is_frame = false;
    bool crc_mismatch = false;
    if (!unwrapWebSerialFrame(raw_line, json_buf, sizeof(json_buf), &is_frame, &crc_mismatch)) {
        if (!is_frame) {
            out_result->handled = false;
            return;
        }
        out_result->handled = true;
        if (crc_mismatch) {
            writeErrorResult(nullptr, -1, "crc_mismatch", nullptr, "CRC-8/DVB-S2 check failed", out_result);
        } else {
            writeErrorResult(nullptr, -1, "bad_frame", nullptr, "Empty or oversized frame", out_result);
        }
        return;
    }

    out_result->handled = true;

    char cmd[32] = {};
    int32_t req_id = -1;
    bool force_flag = false;
    if (!extractTopLevelCmdAndId(json_buf, cmd, sizeof(cmd), &req_id, &force_flag) || cmd[0] == '\0') {
        writeErrorResult(nullptr, req_id, "invalid_json", "cmd", "Missing or invalid cmd string", out_result);
        return;
    }

    if (std::strcmp(cmd, "GET_INFO") == 0) {
        out_result->ok = true;
        serializeInfoJson(ctx.info, out_result->response_json, sizeof(out_result->response_json), cmd, req_id);
        formatWebSerialFrame(out_result->response_json, out_result->framed_line, sizeof(out_result->framed_line));
        return;
    }

    if (std::strcmp(cmd, "GET_CONFIG") == 0) {
        out_result->ok = true;
        serializeConfigEnvelopeJson(ctx.current_config, out_result->response_json,
                                    sizeof(out_result->response_json), cmd, req_id);
        formatWebSerialFrame(out_result->response_json, out_result->framed_line, sizeof(out_result->framed_line));
        return;
    }

    if (std::strcmp(cmd, "SET_CONFIG") == 0) {
        R2MoteConfig candidate{};
        const ConfigValidationResult vr = applyJsonConfigPatch(json_buf, ctx.current_config, &candidate);
        if (!vr.ok) {
            writeErrorResult(cmd, req_id, "invalid_value", vr.failed_field, vr.detail, out_result);
            return;
        }
        out_result->ok = true;
        out_result->action = ProtocolAction::SaveConfig;
        out_result->updated_config = candidate;
        serializeConfigEnvelopeJson(candidate, out_result->response_json,
                                    sizeof(out_result->response_json), cmd, req_id);
        formatWebSerialFrame(out_result->response_json, out_result->framed_line, sizeof(out_result->framed_line));
        return;
    }

    if (std::strcmp(cmd, "GET_STATUS") == 0) {
        out_result->ok = true;
        serializeStatusJson(ctx.status, out_result->response_json, sizeof(out_result->response_json), cmd, req_id);
        formatWebSerialFrame(out_result->response_json, out_result->framed_line, sizeof(out_result->framed_line));
        return;
    }

    if (std::strcmp(cmd, "TEST_RUMBLE") == 0) {
        if (ctx.status.armed) {
            writeErrorResult(cmd, req_id, "armed", nullptr, "Disarm before testing rumble", out_result);
            return;
        }
        if (ctx.info.role != BoardRole::Lite) {
            writeErrorResult(cmd, req_id, "unsupported_role", "role",
                             "TEST_RUMBLE is only supported on R2MOTE_LITE", out_result);
            return;
        }

        uint8_t weak = 180u;
        uint8_t strong = 180u;
        uint16_t duration_ms = 200u;
        const ConfigValidationResult vr = parseTestRumbleJson(json_buf, &weak, &strong, &duration_ms);
        if (!vr.ok) {
            writeErrorResult(cmd, req_id, "invalid_value", vr.failed_field, vr.detail, out_result);
            return;
        }

        out_result->ok = true;
        out_result->action = ProtocolAction::TestRumble;
        out_result->rumble_weak = weak;
        out_result->rumble_strong = strong;
        out_result->rumble_duration_ms = duration_ms;

        size_t pos = 0;
        appendFmt(out_result->response_json, sizeof(out_result->response_json), &pos,
                  "{\"ok\":true,\"cmd\":\"TEST_RUMBLE\"");
        if (req_id >= 0) {
            appendFmt(out_result->response_json, sizeof(out_result->response_json), &pos,
                      ",\"id\":%d", static_cast<int>(req_id));
        }
        appendFmt(out_result->response_json, sizeof(out_result->response_json), &pos,
                  ",\"weak\":%u,\"strong\":%u,\"duration_ms\":%u,\"gamepad_connected\":%s}",
                  static_cast<unsigned>(weak),
                  static_cast<unsigned>(strong),
                  static_cast<unsigned>(duration_ms),
                  ctx.status.gamepad.connected ? "true" : "false");
        formatWebSerialFrame(out_result->response_json, out_result->framed_line, sizeof(out_result->framed_line));
        return;
    }

    if (std::strcmp(cmd, "ENTER_MAINTENANCE") == 0) {
        if (ctx.status.armed) {
            writeErrorResult(cmd, req_id, "armed", nullptr, "Disarm before entering Maintenance Mode", out_result);
            return;
        }
        out_result->ok = true;
        out_result->action = ProtocolAction::EnterMaintenance;
        size_t pos = 0;
        appendFmt(out_result->response_json, sizeof(out_result->response_json), &pos,
                  "{\"ok\":true,\"cmd\":\"ENTER_MAINTENANCE\"");
        if (req_id >= 0) {
            appendFmt(out_result->response_json, sizeof(out_result->response_json), &pos, ",\"id\":%d", static_cast<int>(req_id));
        }
        appendFmt(out_result->response_json, sizeof(out_result->response_json), &pos, ",\"rebooting\":true}");
        formatWebSerialFrame(out_result->response_json, out_result->framed_line, sizeof(out_result->framed_line));
        return;
    }

    if (std::strcmp(cmd, "ENTER_ELRS_PASSTHROUGH") == 0) {
        if (ctx.status.armed) {
            writeErrorResult(cmd, req_id, "armed", nullptr, "Disarm before entering ELRS passthrough", out_result);
            return;
        }
        out_result->ok = true;
        out_result->action = ProtocolAction::EnterElrsPassthrough;
        size_t pos = 0;
        appendFmt(out_result->response_json, sizeof(out_result->response_json), &pos,
                  "{\"ok\":true,\"cmd\":\"ENTER_ELRS_PASSTHROUGH\"");
        if (req_id >= 0) {
            appendFmt(out_result->response_json, sizeof(out_result->response_json), &pos, ",\"id\":%d", static_cast<int>(req_id));
        }
        appendFmt(out_result->response_json, sizeof(out_result->response_json), &pos, ",\"baud\":420000}");
        formatWebSerialFrame(out_result->response_json, out_result->framed_line, sizeof(out_result->framed_line));
        return;
    }

    if (std::strcmp(cmd, "TRIGGER_ELRS_WIFI") == 0) {
        if (ctx.status.armed) {
            writeErrorResult(cmd, req_id, "armed", nullptr, "Disarm before triggering ELRS Wi-Fi", out_result);
            return;
        }
        out_result->ok = true;
        out_result->action = ProtocolAction::TriggerElrsWifi;
        size_t pos = 0;
        appendFmt(out_result->response_json, sizeof(out_result->response_json), &pos,
                  "{\"ok\":true,\"cmd\":\"TRIGGER_ELRS_WIFI\"");
        if (req_id >= 0) {
            appendFmt(out_result->response_json, sizeof(out_result->response_json), &pos, ",\"id\":%d", static_cast<int>(req_id));
        }
        appendFmt(out_result->response_json, sizeof(out_result->response_json), &pos, ",\"triggered\":true}");
        formatWebSerialFrame(out_result->response_json, out_result->framed_line, sizeof(out_result->framed_line));
        return;
    }

    if (std::strcmp(cmd, "REBOOT") == 0) {
        if (ctx.status.armed && !force_flag) {
            writeErrorResult(cmd, req_id, "armed", nullptr, "Disarm before rebooting", out_result);
            return;
        }
        out_result->ok = true;
        out_result->action = ProtocolAction::RebootNormal;
        size_t pos = 0;
        appendFmt(out_result->response_json, sizeof(out_result->response_json), &pos,
                  "{\"ok\":true,\"cmd\":\"REBOOT\"");
        if (req_id >= 0) {
            appendFmt(out_result->response_json, sizeof(out_result->response_json), &pos, ",\"id\":%d", static_cast<int>(req_id));
        }
        appendFmt(out_result->response_json, sizeof(out_result->response_json), &pos, ",\"rebooting\":true}");
        formatWebSerialFrame(out_result->response_json, out_result->framed_line, sizeof(out_result->framed_line));
        return;
    }

    writeErrorResult(cmd, req_id, "unknown_cmd", "cmd", "Unsupported command", out_result);
}

}  // namespace r2mote
