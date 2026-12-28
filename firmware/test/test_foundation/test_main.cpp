#include <cstdint>
#include <cstdio>
#include <cstring>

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
#include "r2mote_led.h"
#include "r2mote_nvs.h"
#include "r2mote_protocol.h"
#include "r2mote_sentinel.h"
#include "r2mote_types.h"

void setUp(void) {}
void tearDown(void) {}

namespace {

using namespace r2mote;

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
    // Silicon trap pins must be rejected
    const int traps[] = {0, 6, 7, 8, 9, 10, 11, 12};
    for (int p : traps) {
        TEST_ASSERT_TRUE(pin_checks::isSiliconTrapPin(p));
        TEST_ASSERT_FALSE(pin_checks::isValidR2MotePin(p));
    }

    // Shared pins match ADR 0007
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

    // Reject out-of-range fields
    R2MoteConfig bad = lite_cfg;
    bad.telem_ratio = 64;  // 1:64 forbidden per ADR 0001 FIFO hygiene
    TEST_ASSERT_FALSE(validateConfig(bad).ok);
    TEST_ASSERT_EQUAL_STRING("telem_ratio", validateConfig(bad).failed_field);

    bad = rx_cfg;
    bad.can_kbps = 333;
    TEST_ASSERT_FALSE(validateConfig(bad).ok);
    TEST_ASSERT_EQUAL_STRING("can_kbps", validateConfig(bad).failed_field);

    bad = rx_cfg;
    bad.fs_timeout_ms = 100;  // Below 150 ms minimum
    TEST_ASSERT_FALSE(validateConfig(bad).ok);
    TEST_ASSERT_EQUAL_STRING("fs_timeout_ms", validateConfig(bad).failed_field);

    bad = lite_cfg;
    std::snprintf(bad.wifi_pass, sizeof(bad.wifi_pass), "%s", "short");  // < 8 WPA2 chars
    TEST_ASSERT_FALSE(validateConfig(bad).ok);
    TEST_ASSERT_EQUAL_STRING("wifi_pass", validateConfig(bad).failed_field);

    // Per-category rumble toggles & compile-time -DR2MOTE_ENABLE_RUMBLE=0/1 gate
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

    // MAC parse/format roundtrip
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

    // 1. Single-chunk validation on matching role
    OtaSentinelStreamValidator lite_val("R2MOTE_LITE");
    TEST_ASSERT_EQUAL(OtaSentinelStatus::Valid, lite_val.feed(valid_lite_bin, sizeof(valid_lite_bin)));
    TEST_ASSERT_EQUAL_STRING("R2MOTE_LITE", lite_val.parsedSentinel().role);
    TEST_ASSERT_EQUAL_STRING("0.1.0-test", lite_val.parsedSentinel().fw_version);
    TEST_ASSERT_EQUAL(OtaSentinelStatus::Valid, lite_val.finishStream());

    // 2. Fragmented 17-byte micro-chunk streaming validation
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

    // 3. Reject cross-board flashing (Lite image uploaded to RX board!)
    OtaSentinelStreamValidator rx_val("R2MOTE_RX");
    TEST_ASSERT_EQUAL(OtaSentinelStatus::RoleMismatch,
                      rx_val.feed(valid_lite_bin, sizeof(valid_lite_bin)));

    // 4. Reject bad 0xBEEFCAFE sentinel magic
    uint8_t bad_magic_bin[512] = {};
    buildMockFirmwareHeader(bad_magic_bin, kEspImageHeaderMagic, kEspAppDescMagic,
                            0xDEADBEEFu, "R2MOTE_LITE");
    OtaSentinelStreamValidator bad_magic_val("R2MOTE_LITE");
    TEST_ASSERT_EQUAL(OtaSentinelStatus::BadSentinelMagic,
                      bad_magic_val.feed(bad_magic_bin, sizeof(bad_magic_bin)));

    // 5. Reject non-ESP image on very first byte
    uint8_t garbage[64] = {0x50, 0x4B, 0x03, 0x04};  // ZIP magic instead of 0xE9
    OtaSentinelStreamValidator zip_val("R2MOTE_LITE");
    TEST_ASSERT_EQUAL(OtaSentinelStatus::BadEspImageHeader, zip_val.feed(garbage, sizeof(garbage)));

    // 6. Reject truncated image (< 0x160 bytes)
    OtaSentinelStreamValidator trunc_val("R2MOTE_LITE");
    TEST_ASSERT_EQUAL(OtaSentinelStatus::NeedMoreBytes, trunc_val.feed(valid_lite_bin, 200));
    TEST_ASSERT_EQUAL(OtaSentinelStatus::TruncatedImage, trunc_val.finishStream());

    // 7. RTC_NOINIT_ATTR Maintenance Mode token XOR integrity & clear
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

    // 1. Sub-debounce bounce (< 30 ms) produces no event
    TEST_ASSERT_EQUAL(ButtonEvent::None, btn.update(10, true, false));
    TEST_ASSERT_EQUAL(ButtonEvent::None, btn.update(25, false, false));
    TEST_ASSERT_EQUAL(ButtonEvent::None, btn.update(60, false, false));

    // 2. Disarmed short press (250 ms) fires ShortPress on release
    TEST_ASSERT_EQUAL(ButtonEvent::None, btn.update(100, true, false));
    TEST_ASSERT_EQUAL(ButtonEvent::None, btn.update(135, true, false));   // debounced pressed at t=135
    TEST_ASSERT_EQUAL(ButtonEvent::None, btn.update(350, false, false));
    TEST_ASSERT_EQUAL(ButtonEvent::ShortPress, btn.update(385, false, false));

    // 3. Disarmed 5,000 ms hold fires LongHold immediately at threshold and NO ShortPress on release
    TEST_ASSERT_EQUAL(ButtonEvent::None, btn.update(1000, true, false));
    TEST_ASSERT_EQUAL(ButtonEvent::None, btn.update(1035, true, false));  // stable press start = 1035
    TEST_ASSERT_EQUAL(ButtonEvent::None, btn.update(6034, true, false));  // 4,999 ms -> not yet
    TEST_ASSERT_EQUAL(ButtonEvent::LongHold, btn.update(6035, true, false));  // 5,000 ms -> fires!
    TEST_ASSERT_EQUAL(ButtonEvent::None, btn.update(6500, true, false));      // does not re-fire
    TEST_ASSERT_EQUAL(ButtonEvent::None, btn.update(6600, false, false));
    TEST_ASSERT_EQUAL(ButtonEvent::None, btn.update(6640, false, false));     // clean release

    // 4. Armed safety lock: neither ShortPress nor 5s LongHold ever fires while armed!
    TEST_ASSERT_EQUAL(ButtonEvent::None, btn.update(7000, true, /*is_armed=*/true));
    TEST_ASSERT_EQUAL(ButtonEvent::None, btn.update(7035, true, /*is_armed=*/true));
    TEST_ASSERT_EQUAL(ButtonEvent::None, btn.update(12500, true, /*is_armed=*/true));
    TEST_ASSERT_EQUAL(ButtonEvent::None, btn.update(12600, false, /*is_armed=*/true));
    TEST_ASSERT_EQUAL(ButtonEvent::None, btn.update(12640, false, /*is_armed=*/false));

    // 5. Post-reboot held-at-boot guard (finger still holding GPIO35 on Maintenance Mode boot)
    ButtonHoldFsm boot_held_btn(ButtonHoldFsm::kBindWifiHoldMs);
    boot_held_btn.reset(0, /*raw_pressed_at_boot=*/true);
    TEST_ASSERT_EQUAL(ButtonEvent::None, boot_held_btn.update(100, true, false));
    TEST_ASSERT_EQUAL(ButtonEvent::None, boot_held_btn.update(6000, true, false));
    TEST_ASSERT_EQUAL(ButtonEvent::None, boot_held_btn.update(6100, false, false));
    TEST_ASSERT_EQUAL(ButtonEvent::None, boot_held_btn.update(6140, false, false));
    // Subsequent fresh short press DOES fire ShortPress cleanly
    TEST_ASSERT_EQUAL(ButtonEvent::None, boot_held_btn.update(6200, true, false));
    TEST_ASSERT_EQUAL(ButtonEvent::None, boot_held_btn.update(6235, true, false));
    TEST_ASSERT_EQUAL(ButtonEvent::None, boot_held_btn.update(6400, false, false));
    TEST_ASSERT_EQUAL(ButtonEvent::ShortPress, boot_held_btn.update(6435, false, false));
}

void test_adc_pwr_scaling_and_soc(void) {
    // R2Mote Lite 2:1 (100k/100k) 1S scaling
    TEST_ASSERT_EQUAL_UINT16(4200, scaleLiteBatteryMv(2100));
    TEST_ASSERT_EQUAL_UINT16(3700, scaleLiteBatteryMv(1850));
    TEST_ASSERT_EQUAL_UINT8(100, estimate1sBatteryPct(4200));
    TEST_ASSERT_EQUAL_UINT8(50, estimate1sBatteryPct(3700));
    TEST_ASSERT_EQUAL_UINT8(25, estimate1sBatteryPct(3600));
    TEST_ASSERT_EQUAL_UINT8(0, estimate1sBatteryPct(3300));
    TEST_ASSERT_EQUAL_UINT8(0, estimate1sBatteryPct(0));  // USB-only with SW_PWR OFF

    // R2Mote RX 11:1 (100k/10k) droid rail scaling (12 V & 24 V 6S LiPo/LiFePO4)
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
    ctx.status.armed = false;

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

    // Verify outbound frame round-trips through unwrapWebSerialFrame + CRC8 check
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

    // 6. ENTER_MAINTENANCE & ENTER_ELRS_PASSTHROUGH & TRIGGER_ELRS_WIFI & REBOOT respect armed state
    dispatchWebSerialLine("R2MOTE:{\"cmd\":\"ENTER_MAINTENANCE\"}\n", ctx, &res);
    TEST_ASSERT_TRUE(res.ok);
    TEST_ASSERT_EQUAL(ProtocolAction::EnterMaintenance, res.action);

    ctx.status.armed = true;
    dispatchWebSerialLine("R2MOTE:{\"cmd\":\"ENTER_MAINTENANCE\"}\n", ctx, &res);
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

    dispatchWebSerialLine("R2MOTE:{\"cmd\":\"GET_STATUS\"}\n", ctx, &res);
    TEST_ASSERT_TRUE(res.ok);
    TEST_ASSERT_NOT_NULL(std::strstr(res.response_json, "\"vbat_mv\":3980"));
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

    // Verify 10-bit BatteryPackTelemetry bit-packing roundtrip (ADR 0005 0x5201)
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
    return UNITY_END();
}
