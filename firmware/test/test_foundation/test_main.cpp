#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#if __has_include(<unity.h>)
#include <unity.h>
#else
// Minimal self-contained Unity-compatible harness for standalone offline g++ verification
namespace mini_unity {
static int g_tests_run = 0;
static int g_tests_failed = 0;
}  // namespace mini_unity

#define UNITY_BEGIN()                                      \
    do {                                                   \
        mini_unity::g_tests_run = 0;                       \
        mini_unity::g_tests_failed = 0;                    \
    } while (0)

#define UNITY_END() (mini_unity::g_tests_failed)

#define RUN_TEST(fn)                                       \
    do {                                                   \
        ++mini_unity::g_tests_run;                         \
        fn();                                              \
        std::printf("[PASS] %s\n", #fn);                   \
    } while (0)

#define TEST_ASSERT_TRUE(cond)                                                         \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::fprintf(stderr, "[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond);     \
            ++mini_unity::g_tests_failed;                                              \
            return;                                                                    \
        }                                                                              \
    } while (0)

#define TEST_ASSERT_FALSE(cond) TEST_ASSERT_TRUE(!(cond))
#define TEST_ASSERT_EQUAL(exp, act) TEST_ASSERT_TRUE((exp) == (act))
#define TEST_ASSERT_EQUAL_INT16(exp, act) TEST_ASSERT_TRUE(static_cast<int16_t>(exp) == static_cast<int16_t>(act))
#define TEST_ASSERT_EQUAL_UINT8(exp, act) TEST_ASSERT_TRUE(static_cast<uint8_t>(exp) == static_cast<uint8_t>(act))
#define TEST_ASSERT_EQUAL_UINT16(exp, act) TEST_ASSERT_TRUE(static_cast<uint16_t>(exp) == static_cast<uint16_t>(act))
#define TEST_ASSERT_EQUAL_UINT32(exp, act) TEST_ASSERT_TRUE(static_cast<uint32_t>(exp) == static_cast<uint32_t>(act))
#define TEST_ASSERT_EQUAL_STRING(exp, act) TEST_ASSERT_TRUE(std::strcmp((exp), (act)) == 0)
#define TEST_ASSERT_NOT_NULL(ptr) TEST_ASSERT_TRUE((ptr) != nullptr)
#endif

#include "pins_common.h"
#include "r2mote_adc_math.h"
#include "r2mote_button.h"
#include "r2mote_crsf_frames.h"
#include "r2mote_crsf_link.h"
#include "r2mote_gamepad.h"
#include "r2mote_led.h"
#include "r2mote_nvs.h"
#include "r2mote_protocol.h"
#include "r2mote_rumble.h"
#include "r2mote_sentinel.h"
#include "r2mote_types.h"

void setUp(void) {}
void tearDown(void) {}

namespace {

using namespace r2mote;

// Deterministic spy/mock for Bluepad32 native uni_bt_allowlist & scan/disconnect operations
class MockBluepadRadioOps final : public BluepadRadioOps {
public:
    bool allowlist_enabled = false;
    std::vector<uint8_t> allowlist_flat_macs;  // 6 bytes per entry
    bool scanning = false;
    int start_scan_calls = 0;
    int stop_scan_calls = 0;
    int disconnect_calls = 0;
    int last_disconnected_idx = -1;
    int persist_calls = 0;
    R2MoteConfig last_persisted_cfg{};

    void allowlistRemoveAll() override {
        allowlist_flat_macs.clear();
    }

    void allowlistAddAddr(const uint8_t mac[kPairedMacLen]) override {
        allowlist_flat_macs.insert(allowlist_flat_macs.end(), mac, mac + kPairedMacLen);
    }

    void allowlistSetEnabled(bool enabled) override {
        allowlist_enabled = enabled;
    }

    void startScanningAndAutoconnect() override {
        scanning = true;
        ++start_scan_calls;
    }

    void stopScanning() override {
        scanning = false;
        ++stop_scan_calls;
    }

    void disconnectDevice(int device_idx) override {
        ++disconnect_calls;
        last_disconnected_idx = device_idx;
    }

    bool persistPairedConfig(const R2MoteConfig& updated_cfg) override {
        ++persist_calls;
        last_persisted_cfg = updated_cfg;
        return true;
    }

    size_t allowlistCount() const {
        return allowlist_flat_macs.size() / kPairedMacLen;
    }

    bool allowlistContains(const uint8_t mac[kPairedMacLen]) const {
        for (size_t off = 0; off + kPairedMacLen <= allowlist_flat_macs.size(); off += kPairedMacLen) {
            if (std::memcmp(&allowlist_flat_macs[off], mac, kPairedMacLen) == 0) {
                return true;
            }
        }
        return false;
    }
};

// Helper building a synthetic 512-byte ESP-IDF firmware.bin header with sentinel at 0x120
void buildMockFirmwareHeader(uint8_t out_bin[512],
                             uint8_t esp_magic,
                             uint32_t app_desc_magic,
                             uint32_t sentinel_magic,
                             const char* role_str) {
    std::memset(out_bin, 0xFF, 512);
    out_bin[0] = esp_magic;
    std::memcpy(out_bin + 0x20u, &app_desc_magic, sizeof(uint32_t));

    R2MoteImageSentinel sent{};
    sent.magic = sentinel_magic;
    sent.struct_version = kR2MoteSentinelVersion;
    sent.header_size = sizeof(R2MoteImageSentinel);
    std::strncpy(sent.role, role_str, sizeof(sent.role) - 1);
    std::strncpy(sent.fw_version, "0.1.0-test", sizeof(sent.fw_version) - 1);
    sent.flash_mb = 4;
    sent.feature_flags = 1;

    std::memcpy(out_bin + kR2MoteSentinelOffset, &sent, sizeof(sent));
}

void test_gpio_pin_constraints(void) {
    const int traps[] = {0, 6, 7, 8, 9, 10, 11, 12};
    for (int p : traps) {
        TEST_ASSERT_TRUE(pin_checks::isSiliconTrapPin(p));
        TEST_ASSERT_FALSE(pin_checks::isValidR2MotePin(p));
    }

    TEST_ASSERT_EQUAL(1, PIN_USB_TXD0);
    TEST_ASSERT_EQUAL(3, PIN_USB_RXD0);
    TEST_ASSERT_EQUAL(2, PIN_LED_STATUS);
    TEST_ASSERT_EQUAL(16, PIN_ELRS_RX);
    TEST_ASSERT_EQUAL(17, PIN_ELRS_TX);
    TEST_ASSERT_EQUAL(21, PIN_I2C_SDA);
    TEST_ASSERT_EQUAL(22, PIN_I2C_SCL);
    TEST_ASSERT_EQUAL(18, PIN_SPI_SCK);
    TEST_ASSERT_EQUAL(19, PIN_SPI_MISO);
    TEST_ASSERT_EQUAL(23, PIN_SPI_MOSI);
    TEST_ASSERT_EQUAL(5, PIN_DISP_CS);
    TEST_ASSERT_EQUAL(27, PIN_DISP_DC);
    TEST_ASSERT_EQUAL(33, PIN_DISP_RES);
    TEST_ASSERT_EQUAL(15, PIN_DISP_BLK);
    TEST_ASSERT_EQUAL(35, PIN_BTN_BIND_WIFI);
    TEST_ASSERT_EQUAL(34, PIN_ADC_PWR);

#ifdef R2MOTE_ROLE_LITE
    TEST_ASSERT_EQUAL(36, PIN_BTN_PAIR);
    TEST_ASSERT_EQUAL(4, PIN_MAX_CS);
    TEST_ASSERT_EQUAL(32, PIN_MAX_RST);
    TEST_ASSERT_EQUAL(39, PIN_MAX_INT);
#endif

#ifdef R2MOTE_ROLE_RX
    TEST_ASSERT_EQUAL(4, PIN_CAN_TX);
    TEST_ASSERT_EQUAL(36, PIN_CAN_RX);
    TEST_ASSERT_EQUAL(32, PIN_DROID_TX);
    TEST_ASSERT_EQUAL(39, PIN_DROID_RX);
    TEST_ASSERT_EQUAL(25, PIN_PWM_CH1);
    TEST_ASSERT_EQUAL(26, PIN_PWM_CH2);
    TEST_ASSERT_EQUAL(13, PIN_PWM_CH3);
    TEST_ASSERT_EQUAL(14, PIN_PWM_CH4);
#endif
}

void test_nvs_defaults_and_validation(void) {
    const R2MoteConfig lite_cfg = R2MoteConfig::defaultsForRole(BoardRole::Lite);
    const R2MoteConfig rx_cfg = R2MoteConfig::defaultsForRole(BoardRole::Rx);

    TEST_ASSERT_EQUAL_UINT16(1, lite_cfg.schema_ver);
    TEST_ASSERT_EQUAL_UINT8(0, lite_cfg.disp_type);
    TEST_ASSERT_EQUAL_UINT8(200, lite_cfg.disp_bright);
    TEST_ASSERT_EQUAL_UINT16(120, lite_cfg.disp_sleep_s);
    TEST_ASSERT_EQUAL_UINT8(30, lite_cfg.osd_cycle_s);
    TEST_ASSERT_EQUAL_UINT8(0, rx_cfg.osd_cycle_s);
    TEST_ASSERT_EQUAL_UINT8(8, lite_cfg.telem_ratio);
    TEST_ASSERT_EQUAL_UINT16(100, lite_cfg.tx_pwr_mw);
    TEST_ASSERT_EQUAL_UINT8(5, lite_cfg.deadzone_pct);
    TEST_ASSERT_EQUAL_UINT8(1, lite_cfg.lock_enabled);
    TEST_ASSERT_FALSE(lite_cfg.hasPairedMac());
    TEST_ASSERT_EQUAL_UINT16(125, rx_cfg.can_kbps);
    TEST_ASSERT_EQUAL_UINT8(50, rx_cfg.can_rate_hz);
    TEST_ASSERT_EQUAL_UINT16(250, rx_cfg.fs_timeout_ms);
    TEST_ASSERT_EQUAL_STRING("r2builders", lite_cfg.wifi_pass);

    TEST_ASSERT_TRUE(validateConfig(lite_cfg).ok);
    TEST_ASSERT_TRUE(validateConfig(rx_cfg).ok);

    R2MoteConfig bad = lite_cfg;
    bad.telem_ratio = 64;
    TEST_ASSERT_FALSE(validateConfig(bad).ok);
    TEST_ASSERT_EQUAL_STRING("telem_ratio", validateConfig(bad).failed_field);

    bad = rx_cfg;
    bad.can_kbps = 333;
    TEST_ASSERT_FALSE(validateConfig(bad).ok);
    TEST_ASSERT_EQUAL_STRING("can_kbps", validateConfig(bad).failed_field);

    bad = rx_cfg;
    bad.fs_timeout_ms = 100;
    TEST_ASSERT_FALSE(validateConfig(bad).ok);
    TEST_ASSERT_EQUAL_STRING("fs_timeout_ms", validateConfig(bad).failed_field);

    bad = lite_cfg;
    std::snprintf(bad.wifi_pass, sizeof(bad.wifi_pass), "%s", "short");
    TEST_ASSERT_FALSE(validateConfig(bad).ok);
    TEST_ASSERT_EQUAL_STRING("wifi_pass", validateConfig(bad).failed_field);

    R2MoteConfig rmb = lite_cfg;
#if defined(R2MOTE_ENABLE_RUMBLE) && (R2MOTE_ENABLE_RUMBLE == 0)
    TEST_ASSERT_FALSE(rmb.isCategoryRumbleEnabled(RumbleCategory::RfFailsafe));
    TEST_ASSERT_FALSE(rmb.isCategoryRumbleEnabled(RumbleCategory::DroidAlarm));
#else
    TEST_ASSERT_TRUE(rmb.isCategoryRumbleEnabled(RumbleCategory::RfFailsafe));
    rmb.rmb_failsafe = 0;
    TEST_ASSERT_FALSE(rmb.isCategoryRumbleEnabled(RumbleCategory::RfFailsafe));
    TEST_ASSERT_TRUE(rmb.isCategoryRumbleEnabled(RumbleCategory::DroidAlarm));
    rmb.rumble_en = 0;
    TEST_ASSERT_FALSE(rmb.isCategoryRumbleEnabled(RumbleCategory::DroidAlarm));
#endif

    uint8_t mac[6] = {};
    TEST_ASSERT_TRUE(parseMacColonHex("A4:C1:38:09:FE:12", mac));
    char mac_out[18] = {};
    formatMacColonHex(mac, mac_out);
    TEST_ASSERT_EQUAL_STRING("A4:C1:38:09:FE:12", mac_out);
    TEST_ASSERT_FALSE(parseMacColonHex("invalid-mac", mac));
}

void test_ota_sentinel_stream_validator_and_rtc_token(void) {
    TEST_ASSERT_EQUAL_UINT32(0x120u, kR2MoteSentinelOffset);
    TEST_ASSERT_EQUAL_UINT32(64u, sizeof(R2MoteImageSentinel));

    uint8_t valid_lite_bin[512] = {};
    buildMockFirmwareHeader(valid_lite_bin, kEspImageHeaderMagic, kEspAppDescMagic,
                            kR2MoteSentinelMagic, "R2MOTE_LITE");

    OtaSentinelStreamValidator lite_val("R2MOTE_LITE");
    TEST_ASSERT_EQUAL(OtaSentinelStatus::Valid, lite_val.feed(valid_lite_bin, sizeof(valid_lite_bin)));
    TEST_ASSERT_EQUAL_STRING("R2MOTE_LITE", lite_val.parsedSentinel().role);
    TEST_ASSERT_EQUAL_STRING("0.1.0-test", lite_val.parsedSentinel().fw_version);
    TEST_ASSERT_EQUAL(OtaSentinelStatus::Valid, lite_val.finishStream());

    OtaSentinelStreamValidator frag_val("R2MOTE_LITE");
    size_t offset = 0;
    OtaSentinelStatus last_st = OtaSentinelStatus::NeedMoreBytes;
    while (offset < sizeof(valid_lite_bin)) {
        const size_t step = (sizeof(valid_lite_bin) - offset > 17) ? 17 : (sizeof(valid_lite_bin) - offset);
        last_st = frag_val.feed(valid_lite_bin + offset, step);
        offset += step;
        if (offset < kR2MoteSentinelWindowEnd) {
            TEST_ASSERT_EQUAL(OtaSentinelStatus::NeedMoreBytes, last_st);
        } else {
            TEST_ASSERT_EQUAL(OtaSentinelStatus::Valid, last_st);
        }
    }

    OtaSentinelStreamValidator rx_val("R2MOTE_RX");
    TEST_ASSERT_EQUAL(OtaSentinelStatus::RoleMismatch,
                      rx_val.feed(valid_lite_bin, sizeof(valid_lite_bin)));

    uint8_t bad_magic_bin[512] = {};
    buildMockFirmwareHeader(bad_magic_bin, kEspImageHeaderMagic, kEspAppDescMagic,
                            0xDEADBEEFu, "R2MOTE_LITE");
    OtaSentinelStreamValidator bad_magic_val("R2MOTE_LITE");
    TEST_ASSERT_EQUAL(OtaSentinelStatus::BadSentinelMagic,
                      bad_magic_val.feed(bad_magic_bin, sizeof(bad_magic_bin)));

    uint8_t garbage[64] = {0x50, 0x4B, 0x03, 0x04};
    OtaSentinelStreamValidator zip_val("R2MOTE_LITE");
    TEST_ASSERT_EQUAL(OtaSentinelStatus::BadEspImageHeader, zip_val.feed(garbage, sizeof(garbage)));

    OtaSentinelStreamValidator trunc_val("R2MOTE_LITE");
    TEST_ASSERT_EQUAL(OtaSentinelStatus::NeedMoreBytes, trunc_val.feed(valid_lite_bin, 200));
    TEST_ASSERT_EQUAL(OtaSentinelStatus::TruncatedImage, trunc_val.finishStream());

    RtcMaintenanceToken tok = makeMaintenanceToken(MaintenanceEntryReason::ButtonHold5s);
    TEST_ASSERT_TRUE(isValidMaintenanceToken(tok));
    tok.checksum_xor ^= 0x01u;
    TEST_ASSERT_FALSE(isValidMaintenanceToken(tok));
    tok = makeMaintenanceToken(MaintenanceEntryReason::WebSerialCommand);
    TEST_ASSERT_TRUE(isValidMaintenanceToken(tok));
    clearMaintenanceToken(tok);
    TEST_ASSERT_FALSE(isValidMaintenanceToken(tok));
}

void test_button_hold_fsm(void) {
    ButtonHoldFsm btn(ButtonHoldFsm::kBindWifiHoldMs);
    btn.reset(0, /*raw_pressed_at_boot=*/false);

    TEST_ASSERT_EQUAL(ButtonEvent::None, btn.update(10, true, false));
    TEST_ASSERT_EQUAL(ButtonEvent::None, btn.update(25, false, false));
    TEST_ASSERT_EQUAL(ButtonEvent::None, btn.update(60, false, false));

    TEST_ASSERT_EQUAL(ButtonEvent::None, btn.update(100, true, false));
    TEST_ASSERT_EQUAL(ButtonEvent::None, btn.update(135, true, false));
    TEST_ASSERT_EQUAL(ButtonEvent::None, btn.update(350, false, false));
    TEST_ASSERT_EQUAL(ButtonEvent::ShortPress, btn.update(385, false, false));

    TEST_ASSERT_EQUAL(ButtonEvent::None, btn.update(1000, true, false));
    TEST_ASSERT_EQUAL(ButtonEvent::None, btn.update(1035, true, false));
    TEST_ASSERT_EQUAL(ButtonEvent::None, btn.update(6034, true, false));
    TEST_ASSERT_EQUAL(ButtonEvent::LongHold, btn.update(6035, true, false));
    TEST_ASSERT_EQUAL(ButtonEvent::None, btn.update(6500, true, false));
    TEST_ASSERT_EQUAL(ButtonEvent::None, btn.update(6600, false, false));
    TEST_ASSERT_EQUAL(ButtonEvent::None, btn.update(6640, false, false));

    TEST_ASSERT_EQUAL(ButtonEvent::None, btn.update(7000, true, /*is_armed=*/true));
    TEST_ASSERT_EQUAL(ButtonEvent::None, btn.update(7035, true, /*is_armed=*/true));
    TEST_ASSERT_EQUAL(ButtonEvent::None, btn.update(12500, true, /*is_armed=*/true));
    TEST_ASSERT_EQUAL(ButtonEvent::None, btn.update(12600, false, /*is_armed=*/true));
    TEST_ASSERT_EQUAL(ButtonEvent::None, btn.update(12640, false, /*is_armed=*/false));

    ButtonHoldFsm boot_held_btn(ButtonHoldFsm::kBindWifiHoldMs);
    boot_held_btn.reset(0, /*raw_pressed_at_boot=*/true);
    TEST_ASSERT_EQUAL(ButtonEvent::None, boot_held_btn.update(100, true, false));
    TEST_ASSERT_EQUAL(ButtonEvent::None, boot_held_btn.update(6000, true, false));
    TEST_ASSERT_EQUAL(ButtonEvent::None, boot_held_btn.update(6100, false, false));
    TEST_ASSERT_EQUAL(ButtonEvent::None, boot_held_btn.update(6140, false, false));
    TEST_ASSERT_EQUAL(ButtonEvent::None, boot_held_btn.update(6200, true, false));
    TEST_ASSERT_EQUAL(ButtonEvent::None, boot_held_btn.update(6235, true, false));
    TEST_ASSERT_EQUAL(ButtonEvent::None, boot_held_btn.update(6400, false, false));
    TEST_ASSERT_EQUAL(ButtonEvent::ShortPress, boot_held_btn.update(6435, false, false));
}

void test_adc_pwr_scaling_and_soc(void) {
    TEST_ASSERT_EQUAL_UINT16(4200, scaleLiteBatteryMv(2100));
    TEST_ASSERT_EQUAL_UINT16(3700, scaleLiteBatteryMv(1850));
    TEST_ASSERT_EQUAL_UINT8(100, estimate1sBatteryPct(4200));
    TEST_ASSERT_EQUAL_UINT8(50, estimate1sBatteryPct(3700));
    TEST_ASSERT_EQUAL_UINT8(25, estimate1sBatteryPct(3600));
    TEST_ASSERT_EQUAL_UINT8(0, estimate1sBatteryPct(3300));
    TEST_ASSERT_EQUAL_UINT8(0, estimate1sBatteryPct(0));

    TEST_ASSERT_EQUAL_UINT16(12100, scaleRxVinMv(1100));
    TEST_ASSERT_EQUAL_UINT16(25300, scaleRxVinMv(2300));
    TEST_ASSERT_EQUAL_UINT16(29150, scaleRxVinMv(2650));
}

void test_webserial_protocol_codec_and_commands(void) {
    ProtocolDispatchContext ctx{};
    ctx.info.role = BoardRole::Lite;
    ctx.info.flash_mb = 4;
    std::snprintf(ctx.info.fw_version, sizeof(ctx.info.fw_version), "%s", "0.1.0");
    ctx.info.sentinel_magic = kR2MoteSentinelMagic;
    ctx.current_config = R2MoteConfig::defaultsForRole(BoardRole::Lite);
    ctx.status.role = BoardRole::Lite;
    ctx.status.mode = OperatingMode::Normal;
    ctx.status.self_test_passed = true;
    ctx.status.power_rail_mv = 3980;
    ctx.status.lite_battery_pct = 86;
    ctx.status.uptime_ms = 5200;
    ctx.status.armed = false;
    ctx.status.gamepad.connected = true;
    ctx.status.gamepad.armed = true;
    ctx.status.gamepad.transport = GamepadTransport::BluetoothBle;
    ctx.status.gamepad.lx = -12345;
    ctx.status.gamepad.ry = 22000;
    ctx.status.gamepad.lt = 128;
    ctx.status.gamepad.rt = 1023;
    ctx.status.gamepad.buttons = static_cast<uint16_t>(R2Btn::A | R2Btn::Menu);
    ctx.status.gamepad.battery_pct = 78;
    ctx.status.gamepad.last_packet_ms = 5192;

    ProtocolDispatchResult res{};

    // 1. ESP-IDF boot/log lines without "R2MOTE:" are ignored cleanly
    dispatchWebSerialLine("I (245) r2mote_main: Booted R2MOTE_LITE\r\n", ctx, &res);
    TEST_ASSERT_FALSE(res.handled);

    // 2. Un-CRC'd GET_INFO request produces valid CRC8-framed response
    dispatchWebSerialLine("R2MOTE:{\"cmd\":\"GET_INFO\",\"id\":7}\n", ctx, &res);
    TEST_ASSERT_TRUE(res.handled);
    TEST_ASSERT_TRUE(res.ok);
    TEST_ASSERT_NOT_NULL(std::strstr(res.response_json, "\"role\":\"R2MOTE_LITE\""));
    TEST_ASSERT_NOT_NULL(std::strstr(res.response_json, "\"id\":7"));
    TEST_ASSERT_NOT_NULL(std::strstr(res.response_json, "\"sentinel_magic\":\"0xBEEFCAFE\""));

    char unwrapped[kWebSerialMaxLineLen] = {};
    bool is_frame = false;
    bool crc_bad = false;
    TEST_ASSERT_TRUE(unwrapWebSerialFrame(res.framed_line, unwrapped, sizeof(unwrapped),
                                          &is_frame, &crc_bad));
    TEST_ASSERT_TRUE(is_frame);
    TEST_ASSERT_FALSE(crc_bad);
    TEST_ASSERT_EQUAL_STRING(res.response_json, unwrapped);

    // 3. Corrupted @XX CRC8 is rejected with crc_mismatch
    dispatchWebSerialLine("R2MOTE:{\"cmd\":\"GET_INFO\"}@00\r\n", ctx, &res);
    TEST_ASSERT_TRUE(res.handled);
    TEST_ASSERT_FALSE(res.ok);
    TEST_ASSERT_NOT_NULL(std::strstr(res.response_json, "\"error\":\"crc_mismatch\""));

    // 4. SET_CONFIG updates multiple fields and validates ranges
    char set_frame[512] = {};
    TEST_ASSERT_TRUE(formatWebSerialFrame(
        "{\"cmd\":\"SET_CONFIG\",\"id\":42,\"config\":{\"can_kbps\":500,\"fs_timeout_ms\":200,"
        "\"rmb_notify\":0,\"paired_mac\":\"11:22:33:44:55:66\",\"wifi_ssid\":\"DroidPit\"}}",
        set_frame, sizeof(set_frame)));
    dispatchWebSerialLine(set_frame, ctx, &res);
    TEST_ASSERT_TRUE(res.ok);
    TEST_ASSERT_EQUAL(ProtocolAction::SaveConfig, res.action);
    TEST_ASSERT_EQUAL_UINT16(500, res.updated_config.can_kbps);
    TEST_ASSERT_EQUAL_UINT16(200, res.updated_config.fs_timeout_ms);
    TEST_ASSERT_EQUAL_UINT8(0, res.updated_config.rmb_notify);
    TEST_ASSERT_EQUAL_UINT8(0x11, res.updated_config.paired_mac[0]);
    TEST_ASSERT_EQUAL_UINT8(0x66, res.updated_config.paired_mac[5]);
    TEST_ASSERT_EQUAL_STRING("DroidPit", res.updated_config.wifi_ssid);

    // 5. SET_CONFIG rejects invalid values without mutating
    dispatchWebSerialLine("R2MOTE:{\"cmd\":\"SET_CONFIG\",\"config\":{\"can_kbps\":999}}\n", ctx, &res);
    TEST_ASSERT_FALSE(res.ok);
    TEST_ASSERT_EQUAL(ProtocolAction::None, res.action);
    TEST_ASSERT_NOT_NULL(std::strstr(res.response_json, "\"field\":\"can_kbps\""));

    // 6. GET_STATUS includes full "gamepad" telemetry object (#14/#17)
    dispatchWebSerialLine("R2MOTE:{\"cmd\":\"GET_STATUS\",\"id\":9}\n", ctx, &res);
    TEST_ASSERT_TRUE(res.ok);
    TEST_ASSERT_NOT_NULL(std::strstr(res.response_json, "\"vbat_mv\":3980"));
    TEST_ASSERT_NOT_NULL(std::strstr(res.response_json, "\"gamepad\":{\"connected\":true,\"armed\":true,\"transport\":\"ble\""));
    TEST_ASSERT_NOT_NULL(std::strstr(res.response_json, "\"lx\":-12345"));
    TEST_ASSERT_NOT_NULL(std::strstr(res.response_json, "\"ry\":22000"));
    TEST_ASSERT_NOT_NULL(std::strstr(res.response_json, "\"rt\":1023"));
    TEST_ASSERT_NOT_NULL(std::strstr(res.response_json, "\"battery_pct\":78"));
    TEST_ASSERT_NOT_NULL(std::strstr(res.response_json, "\"age_ms\":8}"));

    // 7. TEST_RUMBLE disarmed command (#14/#17)
    dispatchWebSerialLine(
        "R2MOTE:{\"cmd\":\"TEST_RUMBLE\",\"id\":11,\"weak\":180,\"strong\":210,\"duration_ms\":200}\n",
        ctx, &res);
    TEST_ASSERT_TRUE(res.ok);
    TEST_ASSERT_EQUAL(ProtocolAction::TestRumble, res.action);
    TEST_ASSERT_EQUAL_UINT8(180, res.rumble_weak);
    TEST_ASSERT_EQUAL_UINT8(210, res.rumble_strong);
    TEST_ASSERT_EQUAL_UINT16(200, res.rumble_duration_ms);
    TEST_ASSERT_NOT_NULL(std::strstr(res.response_json, "\"gamepad_connected\":true"));

    // Reject invalid TEST_RUMBLE duration
    dispatchWebSerialLine("R2MOTE:{\"cmd\":\"TEST_RUMBLE\",\"duration_ms\":5000}\n", ctx, &res);
    TEST_ASSERT_FALSE(res.ok);
    TEST_ASSERT_EQUAL(ProtocolAction::None, res.action);
    TEST_ASSERT_NOT_NULL(std::strstr(res.response_json, "\"field\":\"duration_ms\""));

    // Reject TEST_RUMBLE on R2Mote RX role
    ProtocolDispatchContext rx_ctx = ctx;
    rx_ctx.info.role = BoardRole::Rx;
    dispatchWebSerialLine("R2MOTE:{\"cmd\":\"TEST_RUMBLE\"}\n", rx_ctx, &res);
    TEST_ASSERT_FALSE(res.ok);
    TEST_ASSERT_NOT_NULL(std::strstr(res.response_json, "\"error\":\"unsupported_role\""));

    // 8. Disarmed-only commands respect system armed state
    dispatchWebSerialLine("R2MOTE:{\"cmd\":\"ENTER_MAINTENANCE\"}\n", ctx, &res);
    TEST_ASSERT_TRUE(res.ok);
    TEST_ASSERT_EQUAL(ProtocolAction::EnterMaintenance, res.action);

    ctx.status.armed = true;
    dispatchWebSerialLine("R2MOTE:{\"cmd\":\"ENTER_MAINTENANCE\"}\n", ctx, &res);
    TEST_ASSERT_FALSE(res.ok);
    TEST_ASSERT_EQUAL(ProtocolAction::None, res.action);
    TEST_ASSERT_NOT_NULL(std::strstr(res.response_json, "\"error\":\"armed\""));

    dispatchWebSerialLine("R2MOTE:{\"cmd\":\"TEST_RUMBLE\",\"weak\":180,\"strong\":180,\"duration_ms\":200}\n", ctx, &res);
    TEST_ASSERT_FALSE(res.ok);
    TEST_ASSERT_EQUAL(ProtocolAction::None, res.action);
    TEST_ASSERT_NOT_NULL(std::strstr(res.response_json, "\"error\":\"armed\""));

    dispatchWebSerialLine("R2MOTE:{\"cmd\":\"ENTER_ELRS_PASSTHROUGH\"}\n", ctx, &res);
    TEST_ASSERT_FALSE(res.ok);

    ctx.status.armed = false;
    dispatchWebSerialLine("R2MOTE:{\"cmd\":\"ENTER_ELRS_PASSTHROUGH\"}\n", ctx, &res);
    TEST_ASSERT_TRUE(res.ok);
    TEST_ASSERT_EQUAL(ProtocolAction::EnterElrsPassthrough, res.action);

    dispatchWebSerialLine("R2MOTE:{\"cmd\":\"TRIGGER_ELRS_WIFI\"}\n", ctx, &res);
    TEST_ASSERT_TRUE(res.ok);
    TEST_ASSERT_EQUAL(ProtocolAction::TriggerElrsWifi, res.action);
}

void test_led_patterns_and_crsf_frames(void) {
    TEST_ASSERT_TRUE(StatusLedEngine::evaluatePattern(LedPattern::Booting, 0));
    TEST_ASSERT_TRUE(StatusLedEngine::evaluatePattern(LedPattern::LinkedArmed, 777));
    TEST_ASSERT_TRUE(StatusLedEngine::evaluatePattern(LedPattern::DisarmedSearching, 50));
    TEST_ASSERT_FALSE(StatusLedEngine::evaluatePattern(LedPattern::DisarmedSearching, 500));
    TEST_ASSERT_TRUE(StatusLedEngine::evaluatePattern(LedPattern::FailsafeFastBlink, 50));
    TEST_ASSERT_FALSE(StatusLedEngine::evaluatePattern(LedPattern::FailsafeFastBlink, 150));
    TEST_ASSERT_TRUE(StatusLedEngine::evaluatePattern(LedPattern::PairingDoubleBlink, 50));
    TEST_ASSERT_FALSE(StatusLedEngine::evaluatePattern(LedPattern::PairingDoubleBlink, 150));
    TEST_ASSERT_TRUE(StatusLedEngine::evaluatePattern(LedPattern::PairingDoubleBlink, 250));
    TEST_ASSERT_TRUE(StatusLedEngine::evaluatePattern(LedPattern::MaintenanceBreathingOrPulse, 500));
    TEST_ASSERT_FALSE(StatusLedEngine::evaluatePattern(LedPattern::MaintenanceBreathingOrPulse, 1200));

    uint8_t bind_frame[9] = {};
    TEST_ASSERT_EQUAL(9u, buildCrsfRxBindFrame(bind_frame, 0xECu));
    TEST_ASSERT_EQUAL_UINT8(0x32u, bind_frame[2]);
    TEST_ASSERT_EQUAL_UINT8(0x10u, bind_frame[5]);
    TEST_ASSERT_EQUAL_UINT8(0x01u, bind_frame[6]);
    TEST_ASSERT_EQUAL_UINT8(crc8DvbS2(&bind_frame[2], 6), bind_frame[8]);

    uint8_t wifi_frame[8] = {};
    TEST_ASSERT_EQUAL(8u, buildCrsfElrsTxWifiFrame(wifi_frame));
    TEST_ASSERT_EQUAL_UINT8(0x2Du, wifi_frame[2]);
    TEST_ASSERT_EQUAL_UINT8(0xEEu, wifi_frame[3]);
    TEST_ASSERT_EQUAL_UINT8(crc8DvbS2(&wifi_frame[2], 5), wifi_frame[7]);

    uint8_t bl_frame[6] = {};
    TEST_ASSERT_EQUAL(6u, buildCrsfBootloaderFrame(bl_frame));
    TEST_ASSERT_EQUAL_UINT8('b', bl_frame[3]);
    TEST_ASSERT_EQUAL_UINT8('l', bl_frame[4]);

    BatteryPackTelemetry pack{};
    pack.present = true;
    pack.level = 2;
    pack.pct = 84;
    const uint16_t raw10 = pack.pack10Bit();
    const BatteryPackTelemetry unpacked = BatteryPackTelemetry::unpack10Bit(raw10, 25100);
    TEST_ASSERT_TRUE(unpacked.present);
    TEST_ASSERT_EQUAL_UINT8(2, unpacked.level);
    TEST_ASSERT_EQUAL_UINT8(84, unpacked.pct);
    TEST_ASSERT_EQUAL_UINT16(25100, unpacked.millivolts);
}

void test_gamepad_deadzone_inversion_triggers_and_buttons(void) {
    // 1. 0% deadzone: exact endpoints & monotonic full-range mapping (-512..+511 -> -32767..+32767)
    TEST_ASSERT_EQUAL_INT16(0, normalizeBluepadAxis(0, 0, false));
    TEST_ASSERT_EQUAL_INT16(-32767, normalizeBluepadAxis(-512, 0, false));
    TEST_ASSERT_EQUAL_INT16(32767, normalizeBluepadAxis(511, 0, false));
    TEST_ASSERT_EQUAL_INT16(32767, normalizeBluepadAxis(-512, 0, /*invert=*/true));
    TEST_ASSERT_EQUAL_INT16(-32767, normalizeBluepadAxis(511, 0, /*invert=*/true));

    // 2. Smooth rescaled 5% deadzone: zero inside deadband, zero step-jump right outside, full scale at +/-512/511
    TEST_ASSERT_EQUAL_INT16(0, normalizeBluepadAxis(25, 5, false));
    TEST_ASSERT_EQUAL_INT16(0, normalizeBluepadAxis(-25, 5, false));
    const int16_t edge_pos_5 = normalizeBluepadAxis(26, 5, false);
    const int16_t edge_neg_5 = normalizeBluepadAxis(-26, 5, false);
    TEST_ASSERT_TRUE(edge_pos_5 > 0 && edge_pos_5 < 120);   // Smooth start near 0 (zero jump!)
    TEST_ASSERT_TRUE(edge_neg_5 < 0 && edge_neg_5 > -120);
    TEST_ASSERT_EQUAL_INT16(32767, normalizeBluepadAxis(511, 5, false));
    TEST_ASSERT_EQUAL_INT16(-32767, normalizeBluepadAxis(-512, 5, false));

    // 3. Smooth rescaled 30% deadzone + monotonicity across entire [-512, +511] sweep
    TEST_ASSERT_EQUAL_INT16(0, normalizeBluepadAxis(153, 30, false));
    TEST_ASSERT_EQUAL_INT16(0, normalizeBluepadAxis(-153, 30, false));
    const int16_t edge_pos_30 = normalizeBluepadAxis(154, 30, false);
    TEST_ASSERT_TRUE(edge_pos_30 > 0 && edge_pos_30 < 150);
    TEST_ASSERT_EQUAL_INT16(32767, normalizeBluepadAxis(511, 30, false));
    TEST_ASSERT_EQUAL_INT16(-32767, normalizeBluepadAxis(-512, 30, false));

    int16_t prev = normalizeBluepadAxis(-512, 30, false);
    for (int32_t raw = -511; raw <= 511; ++raw) {
        const int16_t cur = normalizeBluepadAxis(raw, 30, false);
        TEST_ASSERT_TRUE(cur >= prev);
        prev = cur;
    }

    // 4. Lossless 10-bit triggers (0..1023)
    TEST_ASSERT_EQUAL_UINT16(0, normalizeBluepadTrigger(-10));
    TEST_ASSERT_EQUAL_UINT16(0, normalizeBluepadTrigger(0));
    TEST_ASSERT_EQUAL_UINT16(512, normalizeBluepadTrigger(512));
    TEST_ASSERT_EQUAL_UINT16(1023, normalizeBluepadTrigger(1023));
    TEST_ASSERT_EQUAL_UINT16(1023, normalizeBluepadTrigger(2048));

    // 5. All 16 Xbox + PlayStation buttons map cleanly to R2Btn (including asymmetric D-pad & Misc bits)
    TEST_ASSERT_EQUAL_UINT16(R2Btn::A, mapBluepadButtonsToR2Mask(BluepadBits::kButtonA, 0, 0));
    TEST_ASSERT_EQUAL_UINT16(R2Btn::B, mapBluepadButtonsToR2Mask(BluepadBits::kButtonB, 0, 0));
    TEST_ASSERT_EQUAL_UINT16(R2Btn::X, mapBluepadButtonsToR2Mask(BluepadBits::kButtonX, 0, 0));
    TEST_ASSERT_EQUAL_UINT16(R2Btn::Y, mapBluepadButtonsToR2Mask(BluepadBits::kButtonY, 0, 0));
    TEST_ASSERT_EQUAL_UINT16(R2Btn::LB, mapBluepadButtonsToR2Mask(BluepadBits::kButtonShoulderL, 0, 0));
    TEST_ASSERT_EQUAL_UINT16(R2Btn::RB, mapBluepadButtonsToR2Mask(BluepadBits::kButtonShoulderR, 0, 0));
    TEST_ASSERT_EQUAL_UINT16(R2Btn::L3, mapBluepadButtonsToR2Mask(BluepadBits::kButtonThumbL, 0, 0));
    TEST_ASSERT_EQUAL_UINT16(R2Btn::R3, mapBluepadButtonsToR2Mask(BluepadBits::kButtonThumbR, 0, 0));
    TEST_ASSERT_EQUAL_UINT16(R2Btn::DpadUp, mapBluepadButtonsToR2Mask(0, BluepadBits::kDpadUp, 0));
    TEST_ASSERT_EQUAL_UINT16(R2Btn::DpadDown, mapBluepadButtonsToR2Mask(0, BluepadBits::kDpadDown, 0));
    TEST_ASSERT_EQUAL_UINT16(R2Btn::DpadLeft, mapBluepadButtonsToR2Mask(0, BluepadBits::kDpadLeft, 0));
    TEST_ASSERT_EQUAL_UINT16(R2Btn::DpadRight, mapBluepadButtonsToR2Mask(0, BluepadBits::kDpadRight, 0));
    TEST_ASSERT_EQUAL_UINT16(R2Btn::View, mapBluepadButtonsToR2Mask(0, 0, BluepadBits::kMiscSelect));
    TEST_ASSERT_EQUAL_UINT16(R2Btn::Menu, mapBluepadButtonsToR2Mask(0, 0, BluepadBits::kMiscStart));
    TEST_ASSERT_EQUAL_UINT16(R2Btn::Guide, mapBluepadButtonsToR2Mask(0, 0, BluepadBits::kMiscSystem));
    TEST_ASSERT_EQUAL_UINT16(R2Btn::AuxShare, mapBluepadButtonsToR2Mask(0, 0, BluepadBits::kMiscCapture));

    const uint16_t all_16 = mapBluepadButtonsToR2Mask(
        BluepadBits::kButtonA | BluepadBits::kButtonB | BluepadBits::kButtonX | BluepadBits::kButtonY |
            BluepadBits::kButtonShoulderL | BluepadBits::kButtonShoulderR |
            BluepadBits::kButtonThumbL | BluepadBits::kButtonThumbR,
        BluepadBits::kDpadUp | BluepadBits::kDpadDown | BluepadBits::kDpadLeft | BluepadBits::kDpadRight,
        BluepadBits::kMiscSelect | BluepadBits::kMiscStart | BluepadBits::kMiscSystem | BluepadBits::kMiscCapture);
    TEST_ASSERT_EQUAL_UINT16(0xFFFFu, all_16);
}

void test_gamepad_battery_normalization(void) {
    // 1. Unknown sentinel (255)
    TEST_ASSERT_EQUAL_UINT8(255, normalizeBluepadBattery(255, false, false));
    TEST_ASSERT_EQUAL_UINT8(255, normalizeBluepadBattery(255, true, false));
    TEST_ASSERT_EQUAL_UINT8(255, normalizeBluepadBattery(255, false, true));

    // 2. BLE GATT 0x180F 0..100% <-> Bluepad32 0..254 roundtrip is 100% lossless for every integer 0..100
    for (uint16_t pct = 0; pct <= 100; ++pct) {
        const uint8_t raw254 = encodeBlePctToBluepadBattery(static_cast<uint8_t>(pct));
        TEST_ASSERT_TRUE(raw254 <= 254u);
        TEST_ASSERT_EQUAL_UINT8(pct, normalizeBluepadBattery(raw254, false, false));
    }

    // 3. Direct 0..100% flag mode
    TEST_ASSERT_EQUAL_UINT8(0, normalizeBluepadBattery(0, /*direct_pct_mode=*/true, false));
    TEST_ASSERT_EQUAL_UINT8(42, normalizeBluepadBattery(42, /*direct_pct_mode=*/true, false));
    TEST_ASSERT_EQUAL_UINT8(100, normalizeBluepadBattery(100, /*direct_pct_mode=*/true, false));
    TEST_ASSERT_EQUAL_UINT8(255, normalizeBluepadBattery(150, /*direct_pct_mode=*/true, false));

    // 4. Sony DualShock 4 / DualSense (0=unavailable, 1..251 -> 0..100%)
    TEST_ASSERT_EQUAL_UINT8(255, normalizeBluepadBattery(0, false, /*sony_ds_scale=*/true));
    TEST_ASSERT_EQUAL_UINT8(0, normalizeBluepadBattery(1, false, /*sony_ds_scale=*/true));
    TEST_ASSERT_EQUAL_UINT8(20, normalizeBluepadBattery(51, false, /*sony_ds_scale=*/true));
    TEST_ASSERT_EQUAL_UINT8(50, normalizeBluepadBattery(126, false, /*sony_ds_scale=*/true));
    TEST_ASSERT_EQUAL_UINT8(100, normalizeBluepadBattery(251, false, /*sony_ds_scale=*/true));
}

void test_convention_lock_allowlist_and_pair_window(void) {
    MockBluepadRadioOps ops;
    LiteGamepadEngine engine;

    const uint8_t neighbor_mac[6] = {0xDE, 0xAD, 0xBE, 0xEF, 0x00, 0x99};
    const uint8_t xbox_ble_mac[6] = {0xA4, 0xC1, 0x38, 0x19, 0x14, 0x01};
    const uint8_t ps5_mac[6]      = {0xBC, 0x05, 0x4C, 0x0C, 0xE6, 0x77};

    // 1. Fresh unconfigured board at a convention (lock_enabled == 1, paired_mac == 00:00:00:00:00:00):
    //    Scanning stays on, allowlist is enabled & empty, and ANY neighbor controller is rejected!
    R2MoteConfig cfg = R2MoteConfig::defaultsForRole(BoardRole::Lite);
    TEST_ASSERT_EQUAL_UINT8(1, cfg.lock_enabled);
    TEST_ASSERT_FALSE(cfg.hasPairedMac());

    engine.init(cfg, &ops, /*now_ms=*/100, /*raw_pair_pressed_at_boot=*/false);
    TEST_ASSERT_TRUE(ops.allowlist_enabled);
    TEST_ASSERT_EQUAL(0u, ops.allowlistCount());
    TEST_ASSERT_TRUE(ops.scanning);

    TEST_ASSERT_FALSE(engine.onDeviceDiscovered(neighbor_mac));
    TEST_ASSERT_FALSE(engine.onDeviceConnected(0, neighbor_mac, GamepadTransport::BluetoothBle, 200));
    TEST_ASSERT_EQUAL(1, ops.disconnect_calls);
    TEST_ASSERT_EQUAL(0, ops.persist_calls);  // Zero NVS writes on rejected neighbor!

    // 2. Hold PAIR (GPIO36) for 3,000 ms while disarmed -> opens 30,000 ms exclusive pairing window
    engine.tick(300, /*raw_pair_pressed=*/true, /*is_armed=*/false);
    engine.tick(335, /*raw_pair_pressed=*/true, /*is_armed=*/false);   // debounced press start @ 335
    engine.tick(3334, /*raw_pair_pressed=*/true, /*is_armed=*/false);  // 2,999 ms -> not yet
    TEST_ASSERT_FALSE(engine.isPairingActive());
    engine.tick(3335, /*raw_pair_pressed=*/true, /*is_armed=*/false);  // 3,000 ms -> enters pairing!
    TEST_ASSERT_TRUE(engine.isPairingActive());
    TEST_ASSERT_FALSE(ops.allowlist_enabled);
    TEST_ASSERT_TRUE(ops.scanning);
    engine.tick(3400, /*raw_pair_pressed=*/false, /*is_armed=*/false);
    engine.tick(3440, /*raw_pair_pressed=*/false, /*is_armed=*/false);

    // 3. Xbox BLE controller connects inside the 30s window -> saves MAC to NVS, locks allowlist, stops scan!
    TEST_ASSERT_TRUE(engine.onDeviceDiscovered(xbox_ble_mac));
    TEST_ASSERT_TRUE(engine.onDeviceConnected(0, xbox_ble_mac, GamepadTransport::BluetoothBle, 4000));
    TEST_ASSERT_TRUE(engine.onDeviceReady(0, xbox_ble_mac, GamepadTransport::BluetoothBle, 4100));

    TEST_ASSERT_FALSE(engine.isPairingActive());
    TEST_ASSERT_EQUAL(1, ops.persist_calls);
    TEST_ASSERT_EQUAL_UINT8(1, ops.last_persisted_cfg.lock_enabled);
    TEST_ASSERT_TRUE(std::memcmp(ops.last_persisted_cfg.paired_mac, xbox_ble_mac, 6) == 0);
    TEST_ASSERT_TRUE(ops.allowlist_enabled);
    TEST_ASSERT_EQUAL(1u, ops.allowlistCount());
    TEST_ASSERT_TRUE(ops.allowlistContains(xbox_ble_mac));
    TEST_ASSERT_FALSE(ops.scanning);  // 100% of 2.4 GHz airtime freed while driving!

    // 4. Xbox BLE controller powers off / disconnects -> immediately resumes allowlisted scan for BLE reconnect!
    engine.onDeviceDisconnected(0, 8000);
    TEST_ASSERT_TRUE(ops.allowlist_enabled);
    TEST_ASSERT_TRUE(ops.allowlistContains(xbox_ble_mac));
    TEST_ASSERT_TRUE(ops.scanning);

    // Neighbor PS5 pad cannot sneak in during allowlisted reconnection scan, while Xbox BLE reconnects seamlessly!
    TEST_ASSERT_FALSE(engine.onDeviceDiscovered(neighbor_mac));
    TEST_ASSERT_TRUE(engine.onDeviceDiscovered(xbox_ble_mac));
    TEST_ASSERT_TRUE(engine.onDeviceConnected(0, xbox_ble_mac, GamepadTransport::BluetoothBle, 9000));
    TEST_ASSERT_TRUE(engine.onDeviceReady(0, xbox_ble_mac, GamepadTransport::BluetoothBle, 9050));
    TEST_ASSERT_FALSE(ops.scanning);

    // 5. Armed PAIR lock: holding PAIR for 3+ seconds while armed is 100% ignored!
    engine.tick(10000, /*raw_pair_pressed=*/true, /*is_armed=*/true);
    engine.tick(10035, /*raw_pair_pressed=*/true, /*is_armed=*/true);
    engine.tick(14000, /*raw_pair_pressed=*/true, /*is_armed=*/true);
    TEST_ASSERT_FALSE(engine.isPairingActive());
    TEST_ASSERT_TRUE(engine.isBluetoothConnected());
    engine.tick(14100, /*raw_pair_pressed=*/false, /*is_armed=*/false);
    engine.tick(14140, /*raw_pair_pressed=*/false, /*is_armed=*/false);

    // 6. Disarmed 3s PAIR hold while a pad IS connected -> disconnects old pad & opens 30s window;
    //    if 30,000 ms expires with NO new pad connected, restores previous Xbox MAC allowlist & scan!
    const int prev_disc = ops.disconnect_calls;
    engine.tick(15000, /*raw_pair_pressed=*/true, /*is_armed=*/false);
    engine.tick(15035, /*raw_pair_pressed=*/true, /*is_armed=*/false);
    engine.tick(18035, /*raw_pair_pressed=*/true, /*is_armed=*/false);
    TEST_ASSERT_TRUE(engine.isPairingActive());
    TEST_ASSERT_EQUAL(prev_disc + 1, ops.disconnect_calls);
    TEST_ASSERT_FALSE(ops.allowlist_enabled);
    TEST_ASSERT_TRUE(ops.scanning);
    engine.tick(18100, /*raw_pair_pressed=*/false, /*is_armed=*/false);
    engine.tick(18140, /*raw_pair_pressed=*/false, /*is_armed=*/false);

    // Advance 29,999 ms -> still pairing; 30,000 ms -> times out and restores xbox_ble_mac!
    engine.tick(48034, false, false);
    TEST_ASSERT_TRUE(engine.isPairingActive());
    engine.tick(48035, false, false);
    TEST_ASSERT_FALSE(engine.isPairingActive());
    TEST_ASSERT_TRUE(ops.allowlist_enabled);
    TEST_ASSERT_TRUE(ops.allowlistContains(xbox_ble_mac));
    TEST_ASSERT_TRUE(ops.scanning);
    TEST_ASSERT_EQUAL(1, ops.persist_calls);  // Zero extra NVS wear on timeout!

    // 7. Bench unlocked mode (lock_enabled == 0): accepts any controller, stops scan when connected
    R2MoteConfig unlocked_cfg = engine.activeConfig();
    unlocked_cfg.lock_enabled = 0;
    engine.applyConfig(unlocked_cfg, 50000);
    TEST_ASSERT_FALSE(ops.allowlist_enabled);
    TEST_ASSERT_TRUE(ops.scanning);
    TEST_ASSERT_TRUE(engine.onDeviceDiscovered(ps5_mac));
    TEST_ASSERT_TRUE(engine.onDeviceConnected(0, ps5_mac, GamepadTransport::BluetoothClassic, 50100));
    TEST_ASSERT_TRUE(engine.onDeviceReady(0, ps5_mac, GamepadTransport::BluetoothClassic, 50150));
    TEST_ASSERT_FALSE(ops.scanning);
}

void test_hop1_freshness_watchdog_anti_lurch_and_clicks(void) {
    MockBluepadRadioOps ops;
    LiteGamepadEngine engine;

    const uint8_t pad_mac[6] = {0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0x01};
    R2MoteConfig cfg = R2MoteConfig::defaultsForRole(BoardRole::Lite);
    std::memcpy(cfg.paired_mac, pad_mac, 6);
    cfg.deadzone_pct = 5;
    cfg.axis_inv_mask = (1u << 1);  // Invert LY

    engine.init(cfg, &ops, 0, false);
    TEST_ASSERT_TRUE(engine.onDeviceConnected(0, pad_mac, GamepadTransport::BluetoothBle, 1000));
    TEST_ASSERT_TRUE(engine.onDeviceReady(0, pad_mac, GamepadTransport::BluetoothBle, 1020));

    // 1. Connecting with a held stick (axis_y = -400) MUST NOT arm or output non-zero stick (anti-lurch!)
    RawBluepadControllerSample sample{};
    sample.transport = GamepadTransport::BluetoothBle;
    sample.axis_y = -400;
    sample.battery = encodeBlePctToBluepadBattery(83);
    engine.onControllerData(sample, 1030);

    GamepadState st = engine.getLatestState(1250);
    TEST_ASSERT_TRUE(st.connected);
    TEST_ASSERT_FALSE(st.armed);
    TEST_ASSERT_EQUAL_INT16(0, st.ly);
    TEST_ASSERT_EQUAL_UINT8(83, st.battery_pct);

    // 2. Release stick to neutral at t=1300 -> stays disarmed at t=1499 (199ms), arms at t=1500 (200ms)!
    sample.axis_y = 0;
    engine.onControllerData(sample, 1300);
    st = engine.getLatestState(1499);
    TEST_ASSERT_FALSE(st.armed);
    st = engine.getLatestState(1500);  // Verified even without a second BLE packet during idle neutral hold!
    TEST_ASSERT_TRUE(st.armed);

    // 3. Drive stick + atomic rising-edge clicked_buttons across rapid reports
    sample.axis_y = -512;  // Inverted via axis_inv_mask bit1 -> +32767!
    sample.throttle = 900;
    sample.buttons = BluepadBits::kButtonA;
    engine.onControllerData(sample, 1510);

    sample.buttons = BluepadBits::kButtonA | BluepadBits::kButtonY;
    engine.onControllerData(sample, 1518);

    // Non-consuming status peek keeps clicked_buttons intact for CPU1 CRSF/CAN reader
    const GamepadState peek = engine.getLatestState(1520, /*consume_clicks=*/false);
    TEST_ASSERT_TRUE(peek.armed);
    TEST_ASSERT_EQUAL_INT16(32767, peek.ly);
    TEST_ASSERT_EQUAL_UINT16(900, peek.rt);
    TEST_ASSERT_EQUAL_UINT16(R2Btn::A | R2Btn::Y, peek.clicked_buttons);

    // Consuming read returns both rising edges and clears latch atomically
    st = engine.getLatestState(1521, /*consume_clicks=*/true);
    TEST_ASSERT_EQUAL_UINT16(R2Btn::A | R2Btn::Y, st.clicked_buttons);
    st = engine.getLatestState(1522, /*consume_clicks=*/true);
    TEST_ASSERT_EQUAL_UINT16(0, st.clicked_buttons);  // Held buttons do not re-trigger click!
    TEST_ASSERT_EQUAL_UINT16(R2Btn::A | R2Btn::Y, st.buttons);
    TEST_ASSERT_EQUAL_UINT32(1518u, st.last_packet_ms);  // Polling NEVER advances last_packet_ms!

    // 4. < 250 ms (240 ms) Hop-1 packet-freshness failsafe on non-neutral BLE stream:
    //    At t = 1518 + 240 = 1758 ms -> still fresh; at t = 1759 ms (241 ms < 250 ms) -> disarmed + neutral!
    st = engine.getLatestState(1758);
    TEST_ASSERT_TRUE(st.armed);
    TEST_ASSERT_EQUAL_INT16(32767, st.ly);

    st = engine.getLatestState(1759);
    TEST_ASSERT_FALSE(st.armed);
    TEST_ASSERT_EQUAL_INT16(0, st.lx);
    TEST_ASSERT_EQUAL_INT16(0, st.ly);
    TEST_ASSERT_EQUAL_UINT16(0, st.rt);
    TEST_ASSERT_EQUAL_UINT16(0, st.buttons);

    // 5. Continuous BR/EDR (PS5 DualSense) stream trips < 250 ms failsafe even when sticks are centered!
    engine.onDeviceDisconnected(0, 2000);
    TEST_ASSERT_TRUE(engine.onDeviceConnected(0, pad_mac, GamepadTransport::BluetoothClassic, 2100));
    TEST_ASSERT_TRUE(engine.onDeviceReady(0, pad_mac, GamepadTransport::BluetoothClassic, 2120));

    RawBluepadControllerSample ds5{};
    ds5.transport = GamepadTransport::BluetoothClassic;
    ds5.sony_ds_scale = true;
    ds5.battery = 201;  // (8 * 25) + 1 = 80%
    engine.onControllerData(ds5, 2130);
    engine.onControllerData(ds5, 2250);
    engine.onControllerData(ds5, 2340);  // > 200ms neutral -> armed!
    st = engine.getLatestState(2340);
    TEST_ASSERT_TRUE(st.armed);
    TEST_ASSERT_EQUAL_UINT8(80, st.battery_pct);

    // Stall BR/EDR reports beyond 240 ms while centered -> disarms at 2340 + 241 = 2581 ms (< 250 ms)!
    TEST_ASSERT_TRUE(engine.getLatestState(2580).armed);
    st = engine.getLatestState(2581);
    TEST_ASSERT_FALSE(st.armed);

    // 6. Tier 2 MAX3421E USB Host override hook seamlessly overrides Bluetooth without rebooting
    GamepadState usb{};
    usb.connected = true;
    usb.armed = true;
    usb.lx = -16000;
    usb.buttons = static_cast<uint16_t>(R2Btn::X);
    usb.battery_pct = 100;
    usb.last_packet_ms = 2600;
    engine.setUsbGamepadOverride(true, &usb, 2600);

    st = engine.getLatestState(2610, /*consume_clicks=*/true);
    TEST_ASSERT_EQUAL(GamepadTransport::UsbHost, st.transport);
    TEST_ASSERT_TRUE(st.armed);
    TEST_ASSERT_EQUAL_INT16(-16000, st.lx);
    TEST_ASSERT_EQUAL_UINT16(R2Btn::X, st.clicked_buttons);

    engine.setUsbGamepadOverride(false, nullptr, 2620);
    st = engine.getLatestState(2620);
    TEST_ASSERT_EQUAL(GamepadTransport::BluetoothClassic, st.transport);
}

// ---------------------------------------------------------------------------
// Issue #15 Unit Tests: CRSF 0x16 Full Res 12ch Mixed, Stream Resync,
// 0x80 (0xF2) / 0x08 / 0x21 Telemetry, ELRS Boot Configurator, & RumbleEngine
// ---------------------------------------------------------------------------

void test_crsf_0x16_ota8_roundtrip_and_exhaustive_65536_buttons(void) {
    // 1. Primary-source stick center 0 -> 992 -> CRSF_to_UINT10(512) -> UINT10_to_CRSF(992) -> exact 0,
    //    AND OTA_Packet8_s Div2/Mult2 (992 >> 1) << 1 == 992 -> exact 0!
    const uint16_t mid_crsf = encodeStickToCrsf11(0);
    TEST_ASSERT_EQUAL_UINT16(CrsfConst::kChannelMid, mid_crsf);
    TEST_ASSERT_EQUAL_UINT16(512u, elrsCrsfToUint10(mid_crsf));
    TEST_ASSERT_EQUAL_UINT16(CrsfConst::kChannelMid, elrsUint10ToCrsf(elrsCrsfToUint10(mid_crsf)));
    TEST_ASSERT_EQUAL_INT16(0, decodeStickFromCrsf11(elrsUint10ToCrsf(elrsCrsfToUint10(mid_crsf))));
    TEST_ASSERT_EQUAL_UINT16(CrsfConst::kChannelMid,
                             elrsUnpack10ToUInt11Mult2(elrsDecimate11To10Div2(mid_crsf)));
    TEST_ASSERT_EQUAL_INT16(0, decodeStickFromCrsf11(
                                   elrsUnpack10ToUInt11Mult2(elrsDecimate11To10Div2(mid_crsf))));

    // Endpoints (-32767 -> 172, +32767 -> 1811 -> 1810 over OTA8 / 1811 over UINT10) & monotonicity
    TEST_ASSERT_EQUAL_UINT16(172u, encodeStickToCrsf11(-32767));
    TEST_ASSERT_EQUAL_UINT16(1811u, encodeStickToCrsf11(32767));
    TEST_ASSERT_EQUAL_INT16(-32767, decodeStickFromCrsf11(
                                        elrsUnpack10ToUInt11Mult2(elrsDecimate11To10Div2(172u))));
    TEST_ASSERT_EQUAL_INT16(32767, decodeStickFromCrsf11(
                                       elrsUnpack10ToUInt11Mult2(elrsDecimate11To10Div2(1811u))));
    TEST_ASSERT_EQUAL_INT16(32767, decodeStickFromCrsf11(elrsUint10ToCrsf(elrsCrsfToUint10(1811u))));

    int16_t prev_decoded = -32767;
    for (int32_t s = -32767; s <= 32767; s += 64) {
        const uint16_t c11 = encodeStickToCrsf11(static_cast<int16_t>(s));
        const uint16_t ota_c11 = elrsUnpack10ToUInt11Mult2(elrsDecimate11To10Div2(c11));
        const int16_t dec = decodeStickFromCrsf11(ota_c11);
        TEST_ASSERT_TRUE(dec >= prev_decoded);
        prev_decoded = dec;
    }

    // 2. All 1,024 trigger steps (0..1023) on CH5 (LT) and CH6 (RT) round-trip with 0 error across OTA_Packet8_s
    uint16_t rx_ch_state[16] = {};
    for (int i = 0; i < 16; ++i) rx_ch_state[i] = CrsfConst::kChannelMid;

    for (uint16_t trig = 0; trig <= 1023u; ++trig) {
        GamepadState gp{};
        gp.connected = true;
        gp.armed = true;
        gp.lt = trig;
        gp.rt = static_cast<uint16_t>(1023u - trig);

        uint8_t tx23[CrsfConst::kRcFrame23WireSize] = {};
        TEST_ASSERT_EQUAL(CrsfConst::kRcFrame23WireSize, encodeCrsfRcChannelsFrame(gp, tx23));
        TEST_ASSERT_EQUAL_UINT8(0xEEu, tx23[0]);
        TEST_ASSERT_EQUAL_UINT8(25u, tx23[1]);
        TEST_ASSERT_EQUAL_UINT8(0x16u, tx23[2]);
        TEST_ASSERT_EQUAL_UINT8(CrsfConst::kChannelsStatusArmed, tx23[25]);

        ElrsSimulatedOta8Packet ota8{};
        simulateElrsOta8Pack12chMixed(tx23, /*is_high_aux=*/false, &ota8);
        uint8_t rx22[CrsfConst::kRcFrame22WireSize] = {};
        TEST_ASSERT_TRUE(simulateElrsOta8Unpack12chMixed(ota8, rx_ch_state, rx22));

        GamepadState out{};
        TEST_ASSERT_TRUE(decodeCrsfRcChannelsPayload(&rx22[3], 22u, 100u, &out));
        TEST_ASSERT_TRUE(out.armed);
        TEST_ASSERT_EQUAL_UINT16(trig, out.lt);
        TEST_ASSERT_EQUAL_UINT16(static_cast<uint16_t>(1023u - trig), out.rt);
    }

    // 3. Exhaustive 65,536 button bitmask round-trip (0x0000..0xFFFF) across simulated OTA_Packet8_s:
    //    Proves ZERO bit errors and ZERO inter-button chord tearing across CH7 & CH8!
    for (uint32_t mask = 0; mask <= 0xFFFFu; ++mask) {
        GamepadState gp{};
        gp.connected = true;
        gp.armed = (mask & 1u) != 0u;  // Alternate armed/disarmed on every mask too!
        gp.buttons = static_cast<uint16_t>(mask);

        uint8_t tx23[CrsfConst::kRcFrame23WireSize] = {};
        encodeCrsfRcChannelsFrame(gp, tx23);

        ElrsSimulatedOta8Packet ota8{};
        simulateElrsOta8Pack12chMixed(tx23, /*is_high_aux=*/false, &ota8);
        uint8_t rx22[CrsfConst::kRcFrame22WireSize] = {};
        TEST_ASSERT_TRUE(simulateElrsOta8Unpack12chMixed(ota8, rx_ch_state, rx22));

        GamepadState out22{};
        GamepadState out23{};
        TEST_ASSERT_TRUE(decodeCrsfRcChannelsPayload(&rx22[3], 22u, 200u, &out22));
        TEST_ASSERT_TRUE(decodeCrsfRcChannelsPayload(&tx23[3], 23u, 200u, &out23));
        TEST_ASSERT_EQUAL_UINT16(static_cast<uint16_t>(mask), out22.buttons);
        TEST_ASSERT_EQUAL_UINT16(static_cast<uint16_t>(mask), out23.buttons);
        TEST_ASSERT_EQUAL(gp.armed, out22.armed);
        TEST_ASSERT_EQUAL(gp.armed, out23.armed);
    }

    // 4. CH9 battery_pct << 1 (0..100 and 255 unknown) + CH10..12 Pro Aux round-trip in isHighAux = true
    const uint16_t pro_in[3] = {992u, 400u, 1600u};
    for (uint16_t b = 0; b <= 255u; ++b) {
        if (b > 100u && b < 255u) continue;
        GamepadState gp{};
        gp.connected = true;
        gp.armed = true;
        gp.battery_pct = static_cast<uint8_t>(b);

        uint8_t tx23[CrsfConst::kRcFrame23WireSize] = {};
        encodeCrsfRcChannelsFrame(gp, tx23, pro_in);

        ElrsSimulatedOta8Packet ota8_hi{};
        simulateElrsOta8Pack12chMixed(tx23, /*is_high_aux=*/true, &ota8_hi);
        uint8_t rx22[CrsfConst::kRcFrame22WireSize] = {};
        TEST_ASSERT_TRUE(simulateElrsOta8Unpack12chMixed(ota8_hi, rx_ch_state, rx22));

        GamepadState out{};
        uint16_t pro_out[3] = {};
        TEST_ASSERT_TRUE(decodeCrsfRcChannelsPayload(&rx22[3], 22u, 300u, &out, pro_out));
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(b), out.battery_pct);
        TEST_ASSERT_EQUAL_UINT16(992u, pro_out[0]);
        TEST_ASSERT_EQUAL_UINT16(400u, pro_out[1]);
        TEST_ASSERT_EQUAL_UINT16(1600u, pro_out[2]);
    }
}

void test_crsf_stream_parser_noise_resync_and_link_stats(void) {
    CrsfStreamParser parser;

    GamepadState gp{};
    gp.connected = true;
    gp.armed = true;
    gp.lx = -20000;
    gp.ry = 15000;
    gp.buttons = static_cast<uint16_t>(R2Btn::RT | R2Btn::Cross);
    gp.battery_pct = 91;

    uint8_t rc_frame[CrsfConst::kRcFrame23WireSize] = {};
    encodeCrsfRcChannelsFrame(gp, rc_frame);

    CrsfLinkStatistics ls{};
    ls.uplink_rssi_1_neg_dbm = 52;
    ls.uplink_rssi_2_neg_dbm = 44;
    ls.uplink_lq_pct = 99;
    ls.uplink_snr_db = 9;
    ls.active_antenna = 1;  // Select antenna 2 (-44 dBm)
    ls.rf_mode = 6;
    ls.uplink_tx_power_enum = 3;  // 100 mW
    ls.downlink_rssi_neg_dbm = 48;
    ls.downlink_lq_pct = 98;
    ls.downlink_snr_db = 8;

    uint8_t ls_frame[14] = {};
    TEST_ASSERT_EQUAL(14u, encodeCrsfLinkStatisticsFrame(ls, ls_frame));

    // Construct hostile byte stream:
    //  - Random garbage bytes (0x00, 0x55, 0xFF)
    //  - Sync byte with invalid length 0x01 and 0x3F (>62)
    //  - Spoofed [0xC8, 0x3E, 0x16, 0xAA, 0xBB] false 62-byte header right in front of valid rc_frame!
    //  - Corrupted copy of ls_frame (bad CRC) right in front of valid ls_frame!
    std::vector<uint8_t> stream = {
        0x00, 0x55, 0xFF,
        0xC8, 0x01,              // Invalid len < 2
        0xEE, 0x3F,              // Invalid len > 62
        0xC8, 0x3E, 0x16, 0xAA   // Spoofed max-len header directly before real rc_frame!
    };
    stream.insert(stream.end(), rc_frame, rc_frame + sizeof(rc_frame));

    uint8_t corrupt_ls[14] = {};
    std::memcpy(corrupt_ls, ls_frame, sizeof(ls_frame));
    corrupt_ls[13] ^= 0xFFu;  // Bad CRC8
    stream.insert(stream.end(), corrupt_ls, corrupt_ls + sizeof(corrupt_ls));
    stream.insert(stream.end(), ls_frame, ls_frame + sizeof(ls_frame));

    // Also append a second rc_frame so total bytes after the spoofed 0x3E header exceed 64 bytes,
    // proving continuous stream CRC-mismatch resync + pollFrame() drains queued frames immediately,
    // followed by another spoofed 0x3E + 14B ls_frame at EOF to verify resyncStalledFrame()!
    stream.insert(stream.end(), rc_frame, rc_frame + sizeof(rc_frame));
    const uint8_t stalled_tail_hdr[] = {0xC8, 0x3E, 0x99};
    stream.insert(stream.end(), stalled_tail_hdr, stalled_tail_hdr + sizeof(stalled_tail_hdr));
    stream.insert(stream.end(), ls_frame, ls_frame + sizeof(ls_frame));

    int parsed_rc = 0;
    int parsed_ls = 0;
    CrsfFrameView view{};
    auto on_parsed = [&](const CrsfFrameView& v) {
        if (v.type == CrsfConst::kFrameRcChannelsPacked) {
            ++parsed_rc;
            GamepadState dec{};
            TEST_ASSERT_TRUE(decodeCrsfRcChannelsPayload(v.payload, v.payload_len, 500u, &dec));
            TEST_ASSERT_TRUE(dec.armed);
            TEST_ASSERT_EQUAL_UINT16(gp.buttons, dec.buttons);
            TEST_ASSERT_EQUAL_UINT8(91u, dec.battery_pct);
        } else if (v.type == CrsfConst::kFrameLinkStatistics) {
            ++parsed_ls;
            CrsfLinkStatistics dec_ls{};
            TEST_ASSERT_TRUE(decodeCrsfLinkStatisticsPayload(v.payload, v.payload_len, &dec_ls));
            bool linked = false;
            uint8_t lq = 0;
            int8_t rssi = 0;
            applyLinkStatisticsToHealth(BoardRole::Rx, dec_ls, &linked, &lq, &rssi);
            TEST_ASSERT_TRUE(linked);
            TEST_ASSERT_EQUAL_UINT8(99u, lq);
            TEST_ASSERT_EQUAL(-44, static_cast<int>(rssi));

            applyLinkStatisticsToHealth(BoardRole::Lite, dec_ls, &linked, &lq, &rssi);
            TEST_ASSERT_TRUE(linked);
            TEST_ASSERT_EQUAL_UINT8(99u, lq);
            TEST_ASSERT_EQUAL(-44, static_cast<int>(rssi));
        }
    };

    for (uint8_t b : stream) {
        if (parser.feedByte(b, &view)) {
            on_parsed(view);
            while (parser.pollFrame(&view)) {
                on_parsed(view);
            }
        }
    }
    while (parser.bufferedBytes() > 0u) {
        if (parser.resyncStalledFrame(&view)) {
            on_parsed(view);
            while (parser.pollFrame(&view)) {
                on_parsed(view);
            }
        }
    }

    // All 4 valid frames (2 x rc_frame + 2 x ls_frame) MUST be recovered with zero frame loss!
    TEST_ASSERT_EQUAL(2, parsed_rc);
    TEST_ASSERT_EQUAL(2, parsed_ls);
    TEST_ASSERT_TRUE(parser.crcErrors() >= 2u);
    TEST_ASSERT_TRUE(parser.framingResyncs() >= 4u);

    // LQ == 0 marks rf_linked = false and rssi = -120 dBm
    ls.uplink_lq_pct = 0;
    ls.downlink_lq_pct = 0;
    bool linked = true;
    uint8_t lq = 50;
    int8_t rssi = -50;
    applyLinkStatisticsToHealth(BoardRole::Lite, ls, &linked, &lq, &rssi);
    TEST_ASSERT_FALSE(linked);
    TEST_ASSERT_EQUAL_UINT8(0u, lq);
    TEST_ASSERT_EQUAL(-120, static_cast<int>(rssi));
}

void test_crsf_0x80_dirty_slot_rate_limiter_and_0x08_0x21_companions(void) {
    // 1. Strict CRSFRouter count bounds: 1..9 accepted, 0 and >=10 and 0xC8/0xEE rejected!
    TelemetryKvSlot dummy_slots[10] = {};
    for (size_t i = 0; i < 10; ++i) {
        dummy_slots[i] = {TelemetryAppId::kSystemAndCanHealth, static_cast<uint32_t>(i)};
    }
    uint8_t buf[64] = {};
    TEST_ASSERT_EQUAL(0u, encodeCrsfArdupilot0x80Frame(dummy_slots, 0u, buf));
    TEST_ASSERT_EQUAL(0u, encodeCrsfArdupilot0x80Frame(dummy_slots, 10u, buf));
    TEST_ASSERT_TRUE(encodeCrsfArdupilot0x80Frame(dummy_slots, 9u, buf) > 0u);

    const uint8_t forged_addr_count[] = {0xF2u, 0xECu, 0x00, 0x52, 0, 0, 0, 0};
    TelemetryKvSlot out_slots[9] = {};
    size_t out_cnt = 0;
    TEST_ASSERT_FALSE(decodeCrsfArdupilot0x80Payload(forged_addr_count, sizeof(forged_addr_count),
                                                     out_slots, &out_cnt));

    // 2. Dirty-slot 200 ms (<= 5 Hz) rate-limiting + 1 Hz refresh + optional 0x5202/0x5203 omission
    RxTelemetryScheduler sched;
    sched.reset();

    DroidTelemetryState st{};
    st.online_boards_mask = 0x001Fu;
    st.status_flags = 0x01u;  // Armed
    st.battery_left = {true, 2u, 88u, 0u};   // 0 mV initially -> 0x5202 MUST be omitted!
    st.battery_right = {true, 2u, 86u, 0u};
    st.battery_dome = {false, 3u, 127u, 0u}; // rx_vin_mv == 0 -> 0x5203 MUST be omitted!

    sched.updateState(st);

    // At t=0: initial full 0x80 (count == 4: 0x5200, 0x5201, 0x5204, 0x5205), 0x21 ("ARMED"), and 0x08
    uint8_t f0[64] = {};
    uint8_t f1[64] = {};
    uint8_t f2[64] = {};
    uint8_t f3[64] = {};
    const size_t n0 = sched.pollNextFrame(0u, /*rx_failsafe=*/false, /*rx_armed=*/true, f0);
    const size_t n1 = sched.pollNextFrame(0u, false, true, f1);
    const size_t n2 = sched.pollNextFrame(0u, false, true, f2);
    const size_t n3 = sched.pollNextFrame(0u, false, true, f3);
    TEST_ASSERT_TRUE(n0 > 0u);
    TEST_ASSERT_TRUE(n1 > 0u);
    TEST_ASSERT_TRUE(n2 > 0u);
    TEST_ASSERT_EQUAL(0u, n3);

    TEST_ASSERT_EQUAL_UINT8(CrsfConst::kFrameArdupilotResp, f0[2]);
    TEST_ASSERT_TRUE(decodeCrsfArdupilot0x80Payload(&f0[3], n0 - 4u, out_slots, &out_cnt));
    TEST_ASSERT_EQUAL(4u, out_cnt);  // 0x5202, 0x5203, 0x520E, 0x520F omitted when 0!

    TEST_ASSERT_EQUAL_UINT8(CrsfConst::kFrameFlightMode, f1[2]);
    char mode_str[17] = {};
    TEST_ASSERT_TRUE(decodeCrsfFlightModePayload(&f1[3], n1 - 4u, mode_str));
    TEST_ASSERT_EQUAL_STRING("ARMED", mode_str);

    TEST_ASSERT_EQUAL_UINT8(CrsfConst::kFrameBatterySensor, f2[2]);

    // Rapid updates inside the 200 ms cooldown window (t=50 ms and t=120 ms):
    // rumble_seq increments twice (1 -> 2) and sound_track changes -> MUST NOT emit before t=200 ms,
    // and MUST NOT drop rumble_seq!
    st.rumble_cmd = RumbleNotifyPattern::ShortTick;
    st.rumble_seq = 1u;
    sched.updateState(st);
    TEST_ASSERT_EQUAL(0u, sched.pollNextFrame(50u, false, true, buf));

    st.rumble_cmd = RumbleNotifyPattern::DoubleTap;
    st.rumble_seq = 2u;
    st.sound_playing = true;
    st.sound_seq = 5u;
    st.sound_bank = 2u;
    st.sound_track = 42u;
    st.active_effect_id = 8u;
    st.fx_seq = 3u;
    sched.updateState(st);
    TEST_ASSERT_EQUAL(0u, sched.pollNextFrame(120u, false, true, buf));
    TEST_ASSERT_EQUAL(0u, sched.pollNextFrame(199u, false, true, buf));

    // At t=200 ms: window opens! Emits compact dirty-only 0x80 with ONLY 0x5204 & 0x5205 (count == 2),
    // followed by updated 0x21 ("ARMED FX#8")!
    const size_t nd = sched.pollNextFrame(200u, false, true, f0);
    TEST_ASSERT_TRUE(nd > 0u);
    TEST_ASSERT_EQUAL_UINT8(CrsfConst::kFrameArdupilotResp, f0[2]);
    TEST_ASSERT_TRUE(decodeCrsfArdupilot0x80Payload(&f0[3], nd - 4u, out_slots, &out_cnt));
    TEST_ASSERT_EQUAL(2u, out_cnt);
    TEST_ASSERT_EQUAL_UINT16(TelemetryAppId::kActiveSound, out_slots[0].appid);
    TEST_ASSERT_EQUAL_UINT16(TelemetryAppId::kActiveFxAndNotify, out_slots[1].appid);

    DroidTelemetryState rx_decoded{};
    TEST_ASSERT_EQUAL(2u, applyTelemetry0x80Slots(out_slots, out_cnt, 200u, &rx_decoded));
    TEST_ASSERT_TRUE(rx_decoded.sound_playing);
    TEST_ASSERT_EQUAL_UINT8(5u, rx_decoded.sound_seq);
    TEST_ASSERT_EQUAL_UINT8(2u, rx_decoded.sound_bank);
    TEST_ASSERT_EQUAL_UINT16(42u, rx_decoded.sound_track);
    TEST_ASSERT_EQUAL_UINT8(8u, rx_decoded.active_effect_id);
    TEST_ASSERT_EQUAL_UINT8(3u, rx_decoded.fx_seq);
    TEST_ASSERT_EQUAL(RumbleNotifyPattern::DoubleTap, rx_decoded.rumble_cmd);
    TEST_ASSERT_EQUAL_UINT8(2u, rx_decoded.rumble_seq);

    const size_t nfm = sched.pollNextFrame(200u, false, true, f1);
    TEST_ASSERT_TRUE(nfm > 0u);
    TEST_ASSERT_EQUAL_UINT8(CrsfConst::kFrameFlightMode, f1[2]);
    TEST_ASSERT_TRUE(decodeCrsfFlightModePayload(&f1[3], nfm - 4u, mode_str));
    TEST_ASSERT_EQUAL_STRING("ARMED FX#8", mode_str);

    // Populate voltages (25100 mV, 25000 mV, rx_vin 25200 mV) and advance to t=1000 ms (1 Hz full refresh):
    st.battery_left.millivolts = 25100u;
    st.battery_right.millivolts = 25000u;
    st.rx_vin_mv = 25200u;
    sched.updateState(st);

    // Hold during 200..399 ms if checked at 350 ms; let's check directly at 1,000 ms (full 1 Hz refresh):
    const size_t nf_1hz = sched.pollNextFrame(1000u, false, true, f0);
    TEST_ASSERT_TRUE(nf_1hz > 0u);
    TEST_ASSERT_TRUE(decodeCrsfArdupilot0x80Payload(&f0[3], nf_1hz - 4u, out_slots, &out_cnt));
    TEST_ASSERT_EQUAL(6u, out_cnt);  // 0x5200, 0x5201, 0x5202, 0x5203, 0x5204, 0x5205!

    applyTelemetry0x80Slots(out_slots, out_cnt, 1000u, &rx_decoded);
    TEST_ASSERT_EQUAL_UINT16(0x001Fu, rx_decoded.online_boards_mask);
    TEST_ASSERT_EQUAL_UINT16(25100u, rx_decoded.battery_left.millivolts);
    TEST_ASSERT_EQUAL_UINT16(25000u, rx_decoded.battery_right.millivolts);
    TEST_ASSERT_EQUAL_UINT16(25200u, rx_decoded.rx_vin_mv);
    TEST_ASSERT_EQUAL_UINT8(88u, rx_decoded.battery_left.pct);

    // Verify 0x08 BATTERY_SENSOR at t=1000 ms carries big-endian 25.0V (250) and min(88, 86) = 86%
    (void)sched.pollNextFrame(1000u, false, true, f1);  // May be 0x08 (since 0x21 was @ 200 ms)
    CrsfBatterySensor bat08{};
    TEST_ASSERT_EQUAL_UINT8(CrsfConst::kFrameBatterySensor, f1[2]);
    TEST_ASSERT_TRUE(decodeCrsfBatterySensorPayload(&f1[3], 8u, &bat08));
    TEST_ASSERT_EQUAL_UINT16(250u, bat08.voltage_dv);
    TEST_ASSERT_EQUAL_UINT8(86u, bat08.remaining_pct);
}

// Helper to build synthetic ExpressLRS 0x29 DEVICE_INFO and 0x2B PARAMETER_SETTINGS_ENTRY frames
namespace {
size_t buildMockDeviceInfo(uint8_t orig_addr,
                           uint8_t dest_addr,
                           const char* name,
                           uint8_t field_cnt,
                           uint8_t out_frame[64]) {
    const size_t nlen = std::strlen(name) + 1u;
    const size_t payload_len = 2u + nlen + 14u;
    out_frame[0] = CrsfConst::kSyncByte;
    out_frame[1] = static_cast<uint8_t>(1u + payload_len + 1u);
    out_frame[2] = CrsfConst::kFrameDeviceInfo;
    out_frame[3] = dest_addr;
    out_frame[4] = orig_addr;
    std::memcpy(&out_frame[5], name, nlen);
    const size_t off = 5u + nlen;
    std::memset(&out_frame[off], 0, 14u);
    out_frame[off + 0] = 'E';
    out_frame[off + 1] = 'L';
    out_frame[off + 2] = 'R';
    out_frame[off + 3] = 'S';
    out_frame[off + 9] = 4u;  // v4.0.0
    out_frame[off + 12] = field_cnt;
    out_frame[3u + payload_len] = crc8DvbS2(&out_frame[2], 1u + payload_len);
    return 4u + payload_len;
}

size_t buildMockTextSelectionParam(uint8_t orig_addr,
                                   uint8_t dest_addr,
                                   uint8_t field_id,
                                   uint8_t chunk_idx,
                                   const char* name,
                                   const char* options,
                                   uint8_t cur_val,
                                   uint8_t out_frame[64]) {
    uint8_t body[160] = {};
    size_t pos = 0;
    body[pos++] = 0u;  // parent
    body[pos++] = CrsfConst::kParamTypeTextSelection;
    const size_t nlen = std::strlen(name) + 1u;
    std::memcpy(&body[pos], name, nlen);
    pos += nlen;
    const size_t olen = std::strlen(options) + 1u;
    std::memcpy(&body[pos], options, olen);
    pos += olen;
    body[pos++] = cur_val;
    body[pos++] = 0u;    // min
    body[pos++] = 10u;   // max
    body[pos++] = 0u;    // default
    body[pos++] = '\0';  // units

    // Real ExpressLRS CRSFEndpoint.cpp splits parameter bodies into <= 52-byte chunks
    // so total wire length stays <= 64 bytes (4 header + 4 ext/field/rem + 52 data + 1 crc = 61B).
    constexpr size_t kMaxChunkData = 52u;
    const size_t total_chunks = (pos + kMaxChunkData - 1u) / kMaxChunkData;
    const size_t clamped_idx = std::min<size_t>(chunk_idx, total_chunks - 1u);
    const size_t chunk_off = clamped_idx * kMaxChunkData;
    const size_t chunk_len = std::min<size_t>(kMaxChunkData, pos - chunk_off);
    const uint8_t chunks_remain = static_cast<uint8_t>((total_chunks - 1u) - clamped_idx);

    const size_t payload_len = 4u + chunk_len;
    out_frame[0] = CrsfConst::kSyncByte;
    out_frame[1] = static_cast<uint8_t>(1u + payload_len + 1u);
    out_frame[2] = CrsfConst::kFrameParamSettingsEntry;
    out_frame[3] = dest_addr;
    out_frame[4] = orig_addr;
    out_frame[5] = field_id;
    out_frame[6] = chunks_remain;
    std::memcpy(&out_frame[7], &body[chunk_off], chunk_len);
    out_frame[3u + payload_len] = crc8DvbS2(&out_frame[2], 1u + payload_len);
    return 4u + payload_len;
}

size_t buildMockCommandParam(uint8_t orig_addr,
                             uint8_t dest_addr,
                             uint8_t field_id,
                             const char* name,
                             uint8_t out_frame[64]) {
    uint8_t body[64] = {};
    size_t pos = 0;
    body[pos++] = 0u;
    body[pos++] = CrsfConst::kParamTypeCommand;
    const size_t nlen = std::strlen(name) + 1u;
    std::memcpy(&body[pos], name, nlen);
    pos += nlen;
    body[pos++] = 0u;    // lcsIdle
    body[pos++] = 200u;  // timeout
    body[pos++] = '\0';  // info

    const size_t payload_len = 4u + pos;
    out_frame[0] = CrsfConst::kSyncByte;
    out_frame[1] = static_cast<uint8_t>(1u + payload_len + 1u);
    out_frame[2] = CrsfConst::kFrameParamSettingsEntry;
    out_frame[3] = dest_addr;
    out_frame[4] = orig_addr;
    out_frame[5] = field_id;
    out_frame[6] = 0u;
    std::memcpy(&out_frame[7], body, pos);
    out_frame[3u + payload_len] = crc8DvbS2(&out_frame[2], 1u + payload_len);
    return 4u + payload_len;
}
}  // namespace

void test_elrs_boot_param_configurator_lite_rx_and_bare_bench(void) {
    uint8_t tx_buf[64] = {};
    uint8_t rx_buf[64] = {};
    CrsfStreamParser parser;
    CrsfFrameView view{};

    // 1. Bare bench DevKit with NO ELRS module attached: 3 bounded pings -> ModuleAbsent, fallback Wi-Fi 0x0E
    ElrsParamConfigurator bare_cfg;
    R2MoteConfig lite_cfg = R2MoteConfig::defaultsForRole(BoardRole::Lite);
    bare_cfg.start(BoardRole::Lite, lite_cfg, 0u);
    TEST_ASSERT_EQUAL(6u, bare_cfg.poll(0u, tx_buf));     // Attempt 1
    TEST_ASSERT_EQUAL(0u, bare_cfg.poll(100u, tx_buf));
    TEST_ASSERT_EQUAL(6u, bare_cfg.poll(250u, tx_buf));   // Attempt 2
    TEST_ASSERT_EQUAL(6u, bare_cfg.poll(500u, tx_buf));   // Attempt 3
    TEST_ASSERT_EQUAL(0u, bare_cfg.poll(750u, tx_buf));   // Bounded -> ModuleAbsent!
    TEST_ASSERT_EQUAL(ElrsParamConfigState::ModuleAbsent, bare_cfg.state());

    uint8_t wifi_fb[8] = {};
    TEST_ASSERT_EQUAL(8u, bare_cfg.buildTxWifiTriggerFrame(wifi_fb));
    TEST_ASSERT_EQUAL_UINT8(0x0Eu, wifi_fb[5]);

    // 2. R2Mote Lite attached to Stock ExpressLRS v4 Internal RX_AS_TX (0xEE):
    //    Starts in 250Hz + Hybrid;Wide -> switches Packet Rate to 333Hz Full -> rescans Switch Mode ->
    //    writes Full Res 12ch Mixed, Telem Ratio 1:4, Max Power 100, Dynamic Dyn, and caches Enable WiFi!
    lite_cfg.telem_ratio = 4u;
    lite_cfg.tx_pwr_mw = 100u;

    ElrsParamConfigurator tx_cfg;
    tx_cfg.start(BoardRole::Lite, lite_cfg, 1000u);
    TEST_ASSERT_EQUAL(6u, tx_cfg.poll(1000u, tx_buf));
    TEST_ASSERT_EQUAL_UINT8(CrsfConst::kFrameDevicePing, tx_buf[2]);

    uint8_t mock_rate = 2u;     // Initially "250Hz" (idx 2)
    uint8_t mock_sw = 0u;       // Initially "Hybrid" (idx 0)
    uint8_t mock_tlm = 0u;      // Initially "Std" (idx 0)
    uint8_t mock_pwr = 1u;      // Initially "25" (idx 1)
    uint8_t mock_dyn = 0u;      // Initially "Off" (idx 0)

    const size_t di_len = buildMockDeviceInfo(0xEEu, 0xEAu, "RadioMaster XR1", 7u, rx_buf);
    for (size_t i = 0; i < di_len; ++i) parser.feedByte(rx_buf[i], &view);
    size_t out_n = tx_cfg.onFrame(view, 1005u, tx_buf);
    TEST_ASSERT_EQUAL_STRING("RadioMaster XR1", tx_cfg.deviceName());
    TEST_ASSERT_EQUAL(8u, out_n);  // Reads field 1

    uint32_t sim_ms = 1010u;
    while (tx_cfg.isBusy() && sim_ms < 3000u) {
        if (out_n == 8u && tx_buf[2] == CrsfConst::kFrameParamWrite) {
            const uint8_t fid = tx_buf[5];
            const uint8_t val = tx_buf[6];
            if (fid == 1u) mock_sw = val;
            if (fid == 2u) mock_rate = val;
            if (fid == 3u) mock_tlm = val;
            if (fid == 4u) mock_pwr = val;
            if (fid == 5u) mock_dyn = val;
            out_n = 0u;
        }
        if (out_n == 0u) {
            sim_ms += 25u;
            out_n = tx_cfg.poll(sim_ms, tx_buf);
            continue;
        }
        if (out_n == 8u && tx_buf[2] == CrsfConst::kFrameParamRead) {
            const uint8_t fid = tx_buf[5];
            const uint8_t cidx = tx_buf[6];
            size_t plen = 0u;
            if (fid == 1u) {
                // Switch Mode options depend on whether Packet Rate is already 333Hz Full (idx 3)!
                const char* sw_opts = (mock_rate == 3u)
                                          ? "Full Res 8ch;Full Res 16ch Rate/2;Full Res 12ch Mixed"
                                          : "Hybrid;Wide";
                plen = buildMockTextSelectionParam(0xEEu, 0xEAu, 1u, cidx, "Switch Mode", sw_opts, mock_sw, rx_buf);
            } else if (fid == 2u) {
                plen = buildMockTextSelectionParam(
                    0xEEu, 0xEAu, 2u, cidx, "Packet Rate",
                    "50Hz(-115dBm);100Hz Full(-112dBm);250Hz(-108dBm);333Hz Full(-105dBm);500Hz(-105dBm)",
                    mock_rate, rx_buf);
            } else if (fid == 3u) {
                plen = buildMockTextSelectionParam(
                    0xEEu, 0xEAu, 3u, cidx, "Telem Ratio",
                    "Std;Off;1:128;1:64;1:32;1:16;1:8;1:4;1:2;Race",
                    mock_tlm, rx_buf);
            } else if (fid == 4u) {
                plen = buildMockTextSelectionParam(
                    0xEEu, 0xEAu, 4u, cidx, "Max Power", "10;25;50;100", mock_pwr, rx_buf);
            } else if (fid == 5u) {
                plen = buildMockTextSelectionParam(
                    0xEEu, 0xEAu, 5u, cidx, "Dynamic", "Off;Dyn;AUX9;AUX10", mock_dyn, rx_buf);
            } else if (fid == 6u) {
                // Must NOT pick Enable Rx WiFi!
                plen = buildMockCommandParam(0xEEu, 0xEAu, 6u, "Enable Rx WiFi", rx_buf);
            } else if (fid == 7u) {
                plen = buildMockCommandParam(0xEEu, 0xEAu, 7u, "Enable WiFi", rx_buf);
            }
            for (size_t i = 0; i < plen; ++i) parser.feedByte(rx_buf[i], &view);
            sim_ms += 5u;
            out_n = tx_cfg.onFrame(view, sim_ms, tx_buf);
        }
    }

    TEST_ASSERT_EQUAL(ElrsParamConfigState::Completed, tx_cfg.state());
    TEST_ASSERT_EQUAL_UINT8(3u, mock_rate);  // "333Hz Full(-105dBm)"
    TEST_ASSERT_EQUAL_UINT8(2u, mock_sw);    // "Full Res 12ch Mixed" (enforced on pass 2!)
    TEST_ASSERT_EQUAL_UINT8(7u, mock_tlm);   // "1:4"
    TEST_ASSERT_EQUAL_UINT8(3u, mock_pwr);   // "100" mW
    TEST_ASSERT_EQUAL_UINT8(1u, mock_dyn);   // "Dyn"
    TEST_ASSERT_EQUAL_UINT8(7u, tx_cfg.discoveredWifiFieldId());  // Picked "Enable WiFi" (7), NOT Rx WiFi (6)!

    uint8_t wifi_disc[8] = {};
    TEST_ASSERT_EQUAL(8u, tx_cfg.buildTxWifiTriggerFrame(wifi_disc));
    TEST_ASSERT_EQUAL_UINT8(7u, wifi_disc[5]);

    // 3. R2Mote RX attached to Stock ExpressLRS v4 Receiver (0xEC): enforces Failsafe Mode = "No Pulses"
    ElrsParamConfigurator rx_cfg;
    rx_cfg.start(BoardRole::Rx, R2MoteConfig::defaultsForRole(BoardRole::Rx), 5000u);
    TEST_ASSERT_EQUAL(6u, rx_cfg.poll(5000u, tx_buf));
    TEST_ASSERT_EQUAL_UINT8(0xECu, tx_buf[3]);

    const size_t rx_di_len = buildMockDeviceInfo(0xECu, 0xC8u, "RadioMaster RP3 V2", 1u, rx_buf);
    for (size_t i = 0; i < rx_di_len; ++i) parser.feedByte(rx_buf[i], &view);
    out_n = rx_cfg.onFrame(view, 5005u, tx_buf);
    TEST_ASSERT_EQUAL(8u, out_n);

    const size_t fs_len = buildMockTextSelectionParam(
        0xECu, 0xC8u, 1u, 0u, "Failsafe Mode", "No Pulses;Last Pos;Set Pos", /*cur_val=*/1u, rx_buf);
    for (size_t i = 0; i < fs_len; ++i) parser.feedByte(rx_buf[i], &view);
    out_n = rx_cfg.onFrame(view, 5010u, tx_buf);
    TEST_ASSERT_EQUAL(8u, out_n);
    TEST_ASSERT_EQUAL_UINT8(CrsfConst::kFrameParamWrite, tx_buf[2]);
    TEST_ASSERT_EQUAL_UINT8(0xECu, tx_buf[3]);
    TEST_ASSERT_EQUAL_UINT8(1u, tx_buf[5]);
    TEST_ASSERT_EQUAL_UINT8(0u, tx_buf[6]);  // "No Pulses" = index 0!
    TEST_ASSERT_EQUAL(ElrsParamConfigState::Completed, rx_cfg.state());
}

void test_rumble_engine_categories_toggles_rate_cap_and_zero_sound_fx(void) {
    struct RecordedCmd {
        uint32_t ms;
        uint8_t weak;
        uint8_t strong;
        uint16_t dur;
    };
    std::vector<RecordedCmd> history;
    uint32_t cur_now = 0;

    auto cb = +[](uint8_t w, uint8_t s, uint16_t d, void* ctx) -> bool {
        auto* pair = static_cast<std::pair<uint32_t*, std::vector<RecordedCmd>*>*>(ctx);
        pair->second->push_back({*pair->first, w, s, d});
        return true;
    };
    std::pair<uint32_t*, std::vector<RecordedCmd>*> cb_ctx{&cur_now, &history};

    RumbleEngine rmb;
    rmb.reset();
    R2MoteConfig cfg = R2MoteConfig::defaultsForRole(BoardRole::Lite);

    RumbleInputSnapshot in{};
    in.gamepad_connected = true;
    in.gamepad_battery_pct = 255u;  // Unknown -> MUST NOT trigger OperatorLowBattery!
    in.lite_power_rail_mv = 0u;     // USB-only < 1000 mV -> 0% MUST NOT trigger OperatorLowBattery!
    in.lite_battery_pct = 0u;
    in.rf_linked = false;
    in.telemetry_valid = false;

#if defined(R2MOTE_ENABLE_RUMBLE) && (R2MOTE_ENABLE_RUMBLE == 0)
    // Compile-time -DR2MOTE_ENABLE_RUMBLE=0 MUST produce complete silence across all events!
    in.rf_linked = true;
    for (cur_now = 0; cur_now <= 2000; cur_now += 10) {
        TEST_ASSERT_FALSE(rmb.tick(cur_now, cfg, in, cb, &cb_ctx));
    }
    in.rf_linked = false;
    in.gamepad_battery_pct = 15u;
    in.telemetry_valid = true;
    in.telemetry.status_flags = (2u << 3);
    for (cur_now = 2010; cur_now <= 4000; cur_now += 10) {
        TEST_ASSERT_FALSE(rmb.tick(cur_now, cfg, in, cb, &cb_ctx));
    }
    TEST_ASSERT_EQUAL(0u, history.size());
#else
    // 0. Unknown pad battery (255) and USB-only rail (<1000 mV, 0%) produce ZERO false rumble
    for (cur_now = 0; cur_now <= 200; cur_now += 10) {
        rmb.tick(cur_now, cfg, in, cb, &cb_ctx);
    }
    TEST_ASSERT_EQUAL(0u, history.size());

    // 1. LinkReady (rmb_ready): false -> true transition of (gamepad_connected && rf_linked)
    //    -> 1 x 150 ms Weak (180, 0, 150)
    in.rf_linked = true;
    cur_now = 300;
    rmb.tick(cur_now, cfg, in, cb, &cb_ctx);
    TEST_ASSERT_EQUAL(1u, history.size());
    TEST_ASSERT_EQUAL_UINT8(180u, history[0].weak);
    TEST_ASSERT_EQUAL_UINT8(0u, history[0].strong);
    TEST_ASSERT_EQUAL_UINT16(150u, history[0].dur);

    for (cur_now = 310; cur_now <= 600; cur_now += 10) {
        rmb.tick(cur_now, cfg, in, cb, &cb_ctx);
    }
    TEST_ASSERT_EQUAL(1u, history.size());

    // 2. Initial telemetry sync guard + STRICT ZERO vibration on sound_seq / fx_seq changes!
    history.clear();
    in.telemetry_valid = true;
    in.telemetry.last_update_ms = 610;
    in.telemetry.rumble_cmd = RumbleNotifyPattern::Critical;
    in.telemetry.rumble_seq = 9u;  // Non-zero pre-existing seq on boot sync MUST NOT phantom-rumble!
    cur_now = 610;
    rmb.tick(cur_now, cfg, in, cb, &cb_ctx);
    TEST_ASSERT_EQUAL(0u, history.size());

    // Hammer sound_playing, sound_seq, sound_bank, sound_track (0x5204) and active_effect_id, fx_seq (0x5205)
    // 500 times -> MUST produce ZERO motor commands!
    for (uint32_t step = 0; step < 500u; ++step) {
        cur_now += 5u;
        in.telemetry.last_update_ms = cur_now;
        in.telemetry.sound_playing = (step & 1u) != 0u;
        in.telemetry.sound_seq = static_cast<uint8_t>(step & 0x7Fu);
        in.telemetry.sound_bank = static_cast<uint8_t>((step % 5u) + 1u);
        in.telemetry.sound_track = static_cast<uint16_t>(step + 1u);
        in.telemetry.active_effect_id = static_cast<uint8_t>((step % 11u) + 1u);
        in.telemetry.fx_seq = static_cast<uint8_t>(step & 0xFFu);
        rmb.tick(cur_now, cfg, in, cb, &cb_ctx);
    }
    TEST_ASSERT_EQUAL(0u, history.size());

    // 3. Explicit DroidNotify (rmb_notify) when rumble_seq advances:
    //    DoubleTap -> 2 x 80 ms Weak (80 ms ON, 70 ms OFF -> 150 ms apart)
    in.telemetry.rumble_cmd = RumbleNotifyPattern::DoubleTap;
    in.telemetry.rumble_seq = 10u;
    for (uint32_t end_t = cur_now + 400u; cur_now <= end_t; cur_now += 10u) {
        rmb.tick(cur_now, cfg, in, cb, &cb_ctx);
    }
    TEST_ASSERT_EQUAL(2u, history.size());
    TEST_ASSERT_EQUAL_UINT16(80u, history[0].dur);
    TEST_ASSERT_EQUAL_UINT16(80u, history[1].dur);
    TEST_ASSERT_EQUAL_UINT32(150u, history[1].ms - history[0].ms);

    // Toggle rmb_notify = 0 -> advancing rumble_seq produces 0 commands!
    history.clear();
    cfg.rmb_notify = 0u;
    in.telemetry.rumble_cmd = RumbleNotifyPattern::Warning;
    in.telemetry.rumble_seq = 11u;
    for (uint32_t end_t = cur_now + 400u; cur_now <= end_t; cur_now += 10u) {
        rmb.tick(cur_now, cfg, in, cb, &cb_ctx);
    }
    TEST_ASSERT_EQUAL(0u, history.size());
    cfg.rmb_notify = 1u;

    // 4. OperatorLowBattery (rmb_op_bat): <25% (<=24%) -> Strong 200 ms -> Weak 200 ms sweep,
    //    again at <20% (<=19%), and hysteresis reset above 30% (>30%)!
    in.gamepad_battery_pct = 24u;
    for (uint32_t end_t = cur_now + 500u; cur_now <= end_t; cur_now += 10u) {
        rmb.tick(cur_now, cfg, in, cb, &cb_ctx);
    }
    TEST_ASSERT_EQUAL(2u, history.size());
    TEST_ASSERT_EQUAL_UINT8(230u, history[0].strong);
    TEST_ASSERT_EQUAL_UINT16(200u, history[0].dur);
    TEST_ASSERT_EQUAL_UINT8(180u, history[1].weak);
    TEST_ASSERT_EQUAL_UINT16(200u, history[1].dur);

    // Staying at 22% does not re-fire; crossing <=19% fires once more!
    history.clear();
    in.gamepad_battery_pct = 22u;
    for (uint32_t end_t = cur_now + 300u; cur_now <= end_t; cur_now += 10u) {
        rmb.tick(cur_now, cfg, in, cb, &cb_ctx);
    }
    TEST_ASSERT_EQUAL(0u, history.size());

    in.gamepad_battery_pct = 19u;
    for (uint32_t end_t = cur_now + 500u; cur_now <= end_t; cur_now += 10u) {
        rmb.tick(cur_now, cfg, in, cb, &cb_ctx);
    }
    TEST_ASSERT_EQUAL(2u, history.size());

    // Hysteresis: 28% (<=30%) does NOT reset, 31% (>30%) resets so 24% warns again!
    history.clear();
    in.gamepad_battery_pct = 28u;
    rmb.tick(cur_now += 10u, cfg, in, cb, &cb_ctx);
    in.gamepad_battery_pct = 24u;
    rmb.tick(cur_now += 10u, cfg, in, cb, &cb_ctx);
    TEST_ASSERT_EQUAL(0u, history.size());

    in.gamepad_battery_pct = 31u;
    rmb.tick(cur_now += 10u, cfg, in, cb, &cb_ctx);
    in.gamepad_battery_pct = 24u;
    for (uint32_t end_t = cur_now + 500u; cur_now <= end_t; cur_now += 10u) {
        rmb.tick(cur_now, cfg, in, cb, &cb_ctx);
    }
    TEST_ASSERT_EQUAL(2u, history.size());
    in.gamepad_battery_pct = 80u;
    rmb.tick(cur_now += 10u, cfg, in, cb, &cb_ctx);

    // 5. RfFailsafe (rmb_failsafe): 3 x 120 ms Weak on rf_linked true -> false, repeating at +5,000 ms!
    history.clear();
    const uint32_t drop_ms = cur_now + 100u;
    in.rf_linked = false;
    for (cur_now = drop_ms; cur_now < drop_ms + 5600u; cur_now += 10u) {
        rmb.tick(cur_now, cfg, in, cb, &cb_ctx);
    }
    // Burst 1 (3 pulses @ drop_ms, +200, +400) + Burst 2 at drop_ms + 5,000 ms (3 pulses) = 6 pulses!
    TEST_ASSERT_EQUAL(6u, history.size());
    TEST_ASSERT_EQUAL_UINT32(drop_ms, history[0].ms);
    TEST_ASSERT_EQUAL_UINT32(drop_ms + 200u, history[1].ms);
    TEST_ASSERT_EQUAL_UINT32(drop_ms + 400u, history[2].ms);
    TEST_ASSERT_EQUAL_UINT32(drop_ms + 5000u, history[3].ms);

    // 6. <= 10 Hz (>= 100 ms) strict rate cap on preemption + DroidAlarm Warning (2x400) & Critical (3x400):
    history.clear();
    in.rf_linked = true;  // Triggers LinkReady at cur_now!
    cur_now += 200u;
    rmb.tick(cur_now, cfg, in, cb, &cb_ctx);
    TEST_ASSERT_EQUAL(1u, history.size());
    const uint32_t lr_ms = cur_now;

    // 20 ms later, DroidAlarm Critical preempts LinkReady -> MUST wait until lr_ms + 100 ms!
    cur_now = lr_ms + 20u;
    in.telemetry.status_flags = (2u << 3);  // alarm_level = 2 (Critical -> 3 x 400 ms Strong)
    for (; cur_now <= lr_ms + 1800u; cur_now += 10u) {
        rmb.tick(cur_now, cfg, in, cb, &cb_ctx);
    }
    TEST_ASSERT_EQUAL(4u, history.size());  // 1 LinkReady + 3 Critical Strong pulses
    for (size_t i = 1; i < history.size(); ++i) {
        TEST_ASSERT_TRUE(history[i].ms - history[i - 1].ms >= 100u);
    }
    TEST_ASSERT_EQUAL_UINT8(230u, history[1].strong);
    TEST_ASSERT_EQUAL_UINT16(400u, history[1].dur);
#endif
}

void test_crsf_link_engine_end_to_end_and_status_telemetry_json(void) {
    CrsfLinkEngine lite_link;
    CrsfLinkEngine rx_link;
    const R2MoteConfig lite_cfg = R2MoteConfig::defaultsForRole(BoardRole::Lite);
    const R2MoteConfig rx_cfg = R2MoteConfig::defaultsForRole(BoardRole::Rx);

    lite_link.init(BoardRole::Lite, lite_cfg, 0u);
    rx_link.init(BoardRole::Rx, rx_cfg, 0u);

    // Pipe Lite 333 Hz 0x16 uplink -> RX, verifying rising-edge clicks & <250 ms Hop-2 failsafe
    struct WireCapture {
        std::vector<uint8_t> bytes;
    } lite_out, rx_out;

    auto cap_cb = +[](const uint8_t* data, size_t len, void* ctx) {
        auto* w = static_cast<WireCapture*>(ctx);
        w->bytes.insert(w->bytes.end(), data, data + len);
    };

    GamepadState gp{};
    gp.connected = true;
    gp.armed = true;
    gp.lx = 16000;
    gp.lt = 512;
    gp.buttons = static_cast<uint16_t>(R2Btn::Menu | R2Btn::A);
    gp.battery_pct = 74;

    lite_out.bytes.clear();
    lite_link.tick(1000u, &gp, nullptr, cap_cb, &lite_out);
    rx_link.feedRxBytes(lite_out.bytes.data(), lite_out.bytes.size(), 1000u);

    CrsfRxControlSnapshot snap = rx_link.getRxControlSnapshot(1002u, /*consume_clicks=*/true);
    TEST_ASSERT_FALSE(snap.failsafe_active);
    TEST_ASSERT_TRUE(snap.gamepad.armed);
    TEST_ASSERT_EQUAL_UINT16(R2Btn::Menu | R2Btn::A, snap.gamepad.buttons);
    TEST_ASSERT_EQUAL_UINT16(R2Btn::Menu | R2Btn::A, snap.gamepad.clicked_buttons);
    TEST_ASSERT_EQUAL_UINT8(74u, snap.gamepad.battery_pct);

    // Second read while held -> clicked_buttons cleared!
    snap = rx_link.getRxControlSnapshot(1005u, /*consume_clicks=*/true);
    TEST_ASSERT_EQUAL_UINT16(0u, snap.gamepad.clicked_buttons);

    // Stop sending 0x16 frames (ELRS No Pulses) beyond fs_timeout_ms (250 ms) -> RX trips failsafe!
    TEST_ASSERT_FALSE(rx_link.rxFailsafeActive(1250u));
    snap = rx_link.getRxControlSnapshot(1251u, /*consume_clicks=*/true);
    TEST_ASSERT_TRUE(snap.failsafe_active);
    TEST_ASSERT_FALSE(snap.gamepad.armed);
    TEST_ASSERT_EQUAL_INT16(0, snap.gamepad.lx);
    TEST_ASSERT_EQUAL_UINT16(0u, snap.gamepad.buttons);

    // Pipe RX downlink telemetry (0x80 + 0x21 + 0x08) -> Lite -> serializeStatusJson ("telemetry")
    DroidTelemetryState dt{};
    dt.online_boards_mask = 0x001Bu;
    dt.status_flags = 0x01u;
    dt.battery_left = {true, 2u, 85u, 25100u};
    dt.battery_right = {true, 2u, 84u, 25050u};
    dt.rx_vin_mv = 25200u;
    dt.active_effect_id = 8u;
    dt.fx_seq = 4u;
    dt.sound_playing = true;
    dt.sound_seq = 12u;
    dt.sound_bank = 2u;
    dt.sound_track = 42u;
    std::snprintf(dt.flight_mode_label, sizeof(dt.flight_mode_label), "%s", "ARMED FX#8");

    rx_link.setRxDroidTelemetry(dt);
    rx_out.bytes.clear();
    rx_link.tick(2000u, nullptr, nullptr, cap_cb, &rx_out);
    lite_link.feedRxBytes(rx_out.bytes.data(), rx_out.bytes.size(), 2010u);

    SystemHealthState health{};
    health.role = BoardRole::Lite;
    health.uptime_ms = 2055u;
    health.rf_linked = true;
    health.rf_lq_pct = 98u;
    health.rf_rssi_dbm = -47;
    health.telemetry = lite_link.telemetry();

    char status_json[kProtocolJsonBufSize] = {};
    const size_t jlen = serializeStatusJson(health, status_json, sizeof(status_json), "GET_STATUS", 99);
    TEST_ASSERT_TRUE(jlen > 0u && jlen + 32u < sizeof(status_json));
    TEST_ASSERT_NOT_NULL(std::strstr(status_json, "\"rf_linked\":true,\"rf_lq_pct\":98,\"rf_rssi_dbm\":-47"));
    TEST_ASSERT_NOT_NULL(std::strstr(status_json, "\"telemetry\":{\"online_boards_mask\":27"));
    TEST_ASSERT_NOT_NULL(std::strstr(status_json, "\"rx_vin_mv\":25200"));
    TEST_ASSERT_NOT_NULL(std::strstr(status_json, "\"battery_left\":{\"present\":true,\"level\":2,\"pct\":85,\"mv\":25100}"));
    TEST_ASSERT_NOT_NULL(std::strstr(status_json, "\"active_effect_id\":8"));
    TEST_ASSERT_NOT_NULL(std::strstr(status_json, "\"sound_playing\":true,\"sound_seq\":12,\"sound_bank\":2,\"sound_track\":42"));
    TEST_ASSERT_NOT_NULL(std::strstr(status_json, "\"flight_mode_label\":\"ARMED FX#8\",\"age_ms\":45}"));
}

}  // namespace

int main(int /*argc*/, char** /*argv*/) {
    UNITY_BEGIN();
    RUN_TEST(test_gpio_pin_constraints);
    RUN_TEST(test_nvs_defaults_and_validation);
    RUN_TEST(test_ota_sentinel_stream_validator_and_rtc_token);
    RUN_TEST(test_button_hold_fsm);
    RUN_TEST(test_adc_pwr_scaling_and_soc);
    RUN_TEST(test_webserial_protocol_codec_and_commands);
    RUN_TEST(test_led_patterns_and_crsf_frames);
    RUN_TEST(test_gamepad_deadzone_inversion_triggers_and_buttons);
    RUN_TEST(test_gamepad_battery_normalization);
    RUN_TEST(test_convention_lock_allowlist_and_pair_window);
    RUN_TEST(test_hop1_freshness_watchdog_anti_lurch_and_clicks);
    RUN_TEST(test_crsf_0x16_ota8_roundtrip_and_exhaustive_65536_buttons);
    RUN_TEST(test_crsf_stream_parser_noise_resync_and_link_stats);
    RUN_TEST(test_crsf_0x80_dirty_slot_rate_limiter_and_0x08_0x21_companions);
    RUN_TEST(test_elrs_boot_param_configurator_lite_rx_and_bare_bench);
    RUN_TEST(test_rumble_engine_categories_toggles_rate_cap_and_zero_sound_fx);
    RUN_TEST(test_crsf_link_engine_end_to_end_and_status_telemetry_json);
    return UNITY_END();
}
