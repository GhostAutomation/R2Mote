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
#include "r2mote_gamepad.h"
#include "r2mote_led.h"
#include "r2mote_nvs.h"
#include "r2mote_protocol.h"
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
    return UNITY_END();
}
