#include "hal/hal_gamepad_lite.h"

#ifdef R2MOTE_ROLE_LITE

#include <cstring>

#include <btstack.h>
#include <btstack_port_esp32.h>
#include <btstack_run_loop.h>
#include <uni.h>

#include "esp_bt.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "hal/hal_gpio.h"
#include "hal/hal_nvs.h"
#include "hal/hal_ota_boot.h"
#include "r2mote_gamepad.h"
#include "sdkconfig.h"

#ifndef CONFIG_BLUEPAD32_PLATFORM_CUSTOM
#error "R2Mote Lite requires CONFIG_BLUEPAD32_PLATFORM_CUSTOM=y in sdkconfig.lite"
#endif

// Compile-time verification that portable BluepadBits match upstream Bluepad32 uni_gamepad.h
static_assert(r2mote::BluepadBits::kButtonA == BUTTON_A, "BUTTON_A mismatch");
static_assert(r2mote::BluepadBits::kButtonB == BUTTON_B, "BUTTON_B mismatch");
static_assert(r2mote::BluepadBits::kButtonX == BUTTON_X, "BUTTON_X mismatch");
static_assert(r2mote::BluepadBits::kButtonY == BUTTON_Y, "BUTTON_Y mismatch");
static_assert(r2mote::BluepadBits::kButtonShoulderL == BUTTON_SHOULDER_L, "BUTTON_SHOULDER_L mismatch");
static_assert(r2mote::BluepadBits::kButtonShoulderR == BUTTON_SHOULDER_R, "BUTTON_SHOULDER_R mismatch");
static_assert(r2mote::BluepadBits::kButtonTriggerL == BUTTON_TRIGGER_L, "BUTTON_TRIGGER_L mismatch");
static_assert(r2mote::BluepadBits::kButtonTriggerR == BUTTON_TRIGGER_R, "BUTTON_TRIGGER_R mismatch");
static_assert(r2mote::BluepadBits::kButtonThumbL == BUTTON_THUMB_L, "BUTTON_THUMB_L mismatch");
static_assert(r2mote::BluepadBits::kButtonThumbR == BUTTON_THUMB_R, "BUTTON_THUMB_R mismatch");
static_assert(r2mote::BluepadBits::kDpadUp == DPAD_UP, "DPAD_UP mismatch");
static_assert(r2mote::BluepadBits::kDpadDown == DPAD_DOWN, "DPAD_DOWN mismatch");
static_assert(r2mote::BluepadBits::kDpadRight == DPAD_RIGHT, "DPAD_RIGHT mismatch");
static_assert(r2mote::BluepadBits::kDpadLeft == DPAD_LEFT, "DPAD_LEFT mismatch");
static_assert(r2mote::BluepadBits::kMiscSystem == MISC_BUTTON_SYSTEM, "MISC_BUTTON_SYSTEM mismatch");
static_assert(r2mote::BluepadBits::kMiscSelect == MISC_BUTTON_SELECT, "MISC_BUTTON_SELECT mismatch");
static_assert(r2mote::BluepadBits::kMiscStart == MISC_BUTTON_START, "MISC_BUTTON_START mismatch");
static_assert(r2mote::BluepadBits::kMiscCapture == MISC_BUTTON_CAPTURE, "MISC_BUTTON_CAPTURE mismatch");

namespace r2mote::hal {

namespace {

constexpr const char* kTag = "r2mote_gp_lite";
constexpr uint16_t kSonyVendorId = 0x054Cu;

SemaphoreHandle_t s_mutex = nullptr;
StaticSemaphore_t s_mutex_buf;
TaskHandle_t s_bp32_task = nullptr;

bool s_stack_started = false;
bool s_bt_ready = false;
R2MoteConfig s_boot_cfg{};
LiteGamepadEngine s_engine;

// Pending CPU1 -> CPU0 supervisor & live-config sync state (zero dynamic allocation)
struct PendingSupervisorSync {
    bool has_tick = false;
    uint32_t now_ms = 0;
    bool raw_pair_pressed = false;
    bool is_system_armed = false;

    bool has_cfg_update = false;
    R2MoteConfig updated_cfg{};

    bool cb_queued = false;
};
PendingSupervisorSync s_pending_sync{};
btstack_context_callback_registration_t s_supervisor_cb_reg{};

// Pre-allocated static rumble callback registration posted onto CPU0 BTstack run loop
struct PendingRumbleCmd {
    uint8_t weak_mag = 0;
    uint8_t strong_mag = 0;
    uint16_t duration_ms = 0;
    bool pending = false;
    bool cb_queued = false;
};
PendingRumbleCmd s_pending_rumble{};
btstack_context_callback_registration_t s_rumble_cb_reg{};

void ensureMutex() {
    if (s_mutex == nullptr) {
        s_mutex = xSemaphoreCreateMutexStatic(&s_mutex_buf);
    }
}

// Concrete Bluepad32 radio operations bound strictly to native uni_bt_allowlist & _safe APIs.
// NEVER invokes deprecated uni_bt_enable_new_connections_safe!
class Cpu0BluepadRadioOps final : public BluepadRadioOps {
public:
    void allowlistRemoveAll() override {
        (void)uni_bt_allowlist_remove_all();
    }

    void allowlistAddAddr(const uint8_t mac[kPairedMacLen]) override {
        bd_addr_t addr{};
        std::memcpy(addr, mac, sizeof(bd_addr_t));
        (void)uni_bt_allowlist_add_addr(addr);
    }

    void allowlistSetEnabled(bool enabled) override {
        uni_bt_allowlist_set_enabled(enabled);
    }

    void startScanningAndAutoconnect() override {
        uni_bt_start_scanning_and_autoconnect_safe();
    }

    void stopScanning() override {
        uni_bt_stop_scanning_safe();
    }

    void disconnectDevice(int device_idx) override {
        if (device_idx >= 0) {
            uni_bt_disconnect_device_safe(device_idx);
        }
    }

    bool persistPairedConfig(const R2MoteConfig& updated_cfg) override {
        return updateActiveConfigAndPersist(updated_cfg);
    }
};

Cpu0BluepadRadioOps s_radio_ops;

GamepadTransport resolveDeviceTransport(const uni_hid_device_t* d) {
    if (d == nullptr) {
        return GamepadTransport::None;
    }
    if (d->conn.protocol == UNI_BT_CONN_PROTOCOL_BLE) {
        return GamepadTransport::BluetoothBle;
    }
    if (d->conn.protocol == UNI_BT_CONN_PROTOCOL_BR_EDR) {
        return GamepadTransport::BluetoothClassic;
    }
    if (gap_get_connection_type(d->conn.handle) == GAP_CONNECTION_LE) {
        return GamepadTransport::BluetoothBle;
    }
    return GamepadTransport::BluetoothClassic;
}

bool isSonyDualShockOrDualSense(const uni_hid_device_t* d) {
    if (d == nullptr) {
        return false;
    }
    if (uni_hid_device_get_vendor_id(d) == kSonyVendorId) {
        return true;
    }
    return (d->controller_type == CONTROLLER_TYPE_PS4Controller) ||
           (d->controller_type == CONTROLLER_TYPE_PS5Controller);
}

void configureModerateBluetoothTxPower() {
    // ADR 0002: Cap pocket/belt Bluetooth (~40-60 cm) to moderate 0..+3 dBm TX power
    // so BTDM never desensitizes the adjacent 2.4 GHz ExpressLRS radio.
    const esp_err_t bredr_err = esp_bredr_tx_power_set(ESP_PWR_LVL_N0, ESP_PWR_LVL_P3);
    const esp_err_t ble_def_err = esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_DEFAULT, ESP_PWR_LVL_P3);
    (void)esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_ADV, ESP_PWR_LVL_P3);
    (void)esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_SCAN, ESP_PWR_LVL_P3);

    ESP_LOGI(kTag, "Configured moderate BT TX power (0..+3 dBm): bredr=%d ble=%d",
             static_cast<int>(bredr_err), static_cast<int>(ble_def_err));
}

// Executed exclusively on CPU0's BTstack main run loop
void onSupervisorMainThreadCallback(void* /*context*/) {
    ensureMutex();
    xSemaphoreTake(s_mutex, portMAX_DELAY);

    const bool do_cfg = s_pending_sync.has_cfg_update;
    const R2MoteConfig cfg_copy = s_pending_sync.updated_cfg;
    s_pending_sync.has_cfg_update = false;

    const bool do_tick = s_pending_sync.has_tick;
    const uint32_t now_ms = s_pending_sync.now_ms;
    const bool pair_pressed = s_pending_sync.raw_pair_pressed;
    const bool is_armed = s_pending_sync.is_system_armed;
    s_pending_sync.has_tick = false;
    s_pending_sync.cb_queued = false;

    if (s_bt_ready) {
        if (do_cfg) {
            s_engine.applyConfig(cfg_copy, now_ms);
        }
        if (do_tick) {
            s_engine.tick(now_ms, pair_pressed, is_armed);
        }
    }

    xSemaphoreGive(s_mutex);
}

// Executed exclusively on CPU0's BTstack main run loop
void onRumbleMainThreadCallback(void* /*context*/) {
    ensureMutex();
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    const bool has_cmd = s_pending_rumble.pending;
    const uint8_t weak_mag = s_pending_rumble.weak_mag;
    const uint8_t strong_mag = s_pending_rumble.strong_mag;
    const uint16_t duration_ms = s_pending_rumble.duration_ms;
    const int dev_idx = s_engine.activeDeviceIdx();
    const bool bt_connected = s_engine.isBluetoothConnected();
    s_pending_rumble.pending = false;
    s_pending_rumble.cb_queued = false;
    xSemaphoreGive(s_mutex);

    if (!has_cmd || !bt_connected || dev_idx < 0) {
        return;
    }

    uni_hid_device_t* d = uni_hid_device_get_instance_for_idx(dev_idx);
    if (d != nullptr && uni_bt_conn_is_connected(&d->conn) &&
        d->report_parser.play_dual_rumble != nullptr) {
        d->report_parser.play_dual_rumble(d, 0 /* start_delay_ms */, duration_ms, weak_mag, strong_mag);
    }
}

// ---------------------------------------------------------------------------
// Bluepad32 uni_platform callbacks (all run on CPU0 BTstack thread)
// ---------------------------------------------------------------------------
void platInit(int argc, const char** argv) {
    (void)argc;
    (void)argv;
}

void platOnInitComplete() {
    configureModerateBluetoothTxPower();

    // Accept gamepads only (ignore mice/keyboards at discovery) and keep BR/EDR page scan open
    // behind uni_bt_allowlist filtering.
    uni_hid_device_set_allowed_types(UNI_HID_DEVICE_TYPE_GAMEPAD);
    uni_bt_allow_incoming_connections(true);

    ensureMutex();
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    const uint32_t now_ms = millis32();
    s_engine.init(s_boot_cfg, &s_radio_ops, now_ms, readPairButtonPressed());
    s_bt_ready = true;
    xSemaphoreGive(s_mutex);

    ESP_LOGI(kTag,
             "Bluepad32 ready on CPU%d | lock_enabled=%u | has_paired_mac=%u",
             static_cast<int>(xPortGetCoreID()),
             static_cast<unsigned>(s_boot_cfg.lock_enabled),
             static_cast<unsigned>(s_boot_cfg.hasPairedMac() ? 1u : 0u));
}

uni_error_t platOnDeviceDiscovered(bd_addr_t addr, const char* name, uint16_t cod, uint8_t rssi) {
    (void)name;
    (void)cod;
    (void)rssi;

    ensureMutex();
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    const bool allowed = s_engine.onDeviceDiscovered(addr);
    xSemaphoreGive(s_mutex);

    return allowed ? UNI_ERROR_SUCCESS : UNI_ERROR_IGNORE_DEVICE;
}

void platOnDeviceConnected(uni_hid_device_t* d) {
    if (d == nullptr) {
        return;
    }
    const int idx = static_cast<int>(uni_hid_device_get_idx_for_instance(d));
    const GamepadTransport transport = resolveDeviceTransport(d);
    const uint32_t now_ms = millis32();

    ensureMutex();
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    const bool accepted = s_engine.onDeviceConnected(idx, d->conn.btaddr, transport, now_ms);
    xSemaphoreGive(s_mutex);

    if (!accepted) {
        ESP_LOGW(kTag, "Rejected un-allowlisted connection attempt during Convention Lock");
    }
}

uni_error_t platOnDeviceReady(uni_hid_device_t* d) {
    if (d == nullptr || uni_hid_device_is_virtual_device(d)) {
        return UNI_ERROR_IGNORE_DEVICE;
    }

    const int idx = static_cast<int>(uni_hid_device_get_idx_for_instance(d));
    const GamepadTransport transport = resolveDeviceTransport(d);
    const uint32_t now_ms = millis32();

    ensureMutex();
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    const bool was_pairing = s_engine.isPairingActive();
    const bool accepted = s_engine.onDeviceReady(idx, d->conn.btaddr, transport, now_ms);
    const R2MoteConfig active_cfg = s_engine.activeConfig();
    xSemaphoreGive(s_mutex);

    if (!accepted) {
        ESP_LOGW(kTag, "Declined ready controller outside Convention Lock allowlist");
        return UNI_ERROR_IGNORE_DEVICE;
    }

    if (d->report_parser.set_player_leds != nullptr) {
        d->report_parser.set_player_leds(d, GAMEPAD_SEAT_A);
    }

    char mac_str[18] = {};
    formatMacColonHex(active_cfg.paired_mac, mac_str);
    ESP_LOGI(kTag,
             "Controller ready (%s, idx=%d)%s | paired_mac=%s | scan stopped for 2.4GHz ELRS",
             gamepadTransportString(transport),
             idx,
             was_pairing ? " [NEW CONVENTION LOCK BOND SAVED]" : "",
             mac_str);

    return UNI_ERROR_SUCCESS;
}

void platOnDeviceDisconnected(uni_hid_device_t* d) {
    const int idx = (d != nullptr) ? static_cast<int>(uni_hid_device_get_idx_for_instance(d)) : -1;
    const uint32_t now_ms = millis32();

    ensureMutex();
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    s_engine.onDeviceDisconnected(idx, now_ms);
    xSemaphoreGive(s_mutex);

    ESP_LOGW(kTag, "Controller disconnected (idx=%d) -> disarmed neutral + resumed allowlisted scan", idx);
}

void platOnControllerData(uni_hid_device_t* d, uni_controller_t* ctl) {
    if (d == nullptr || ctl == nullptr || ctl->klass != UNI_CONTROLLER_CLASS_GAMEPAD) {
        return;
    }

    RawBluepadControllerSample sample{};
    sample.axis_x = ctl->gamepad.axis_x;
    sample.axis_y = ctl->gamepad.axis_y;
    sample.axis_rx = ctl->gamepad.axis_rx;
    sample.axis_ry = ctl->gamepad.axis_ry;
    sample.brake = ctl->gamepad.brake;
    sample.throttle = ctl->gamepad.throttle;
    sample.buttons = ctl->gamepad.buttons;
    sample.dpad = ctl->gamepad.dpad;
    sample.misc_buttons = ctl->gamepad.misc_buttons;
    sample.battery = ctl->battery;
    sample.direct_pct_mode = false;
    sample.sony_ds_scale = isSonyDualShockOrDualSense(d);
    sample.transport = resolveDeviceTransport(d);

    const uint32_t now_ms = millis32();

    ensureMutex();
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    s_engine.onControllerData(sample, now_ms);
    xSemaphoreGive(s_mutex);
}

const uni_property_t* platGetProperty(uni_property_idx_t /*idx*/) {
    return nullptr;
}

void platOnOobEvent(uni_platform_oob_event_t /*event*/, void* /*data*/) {}

uni_platform* getR2MoteLitePlatform() {
    static uni_platform s_plat = {};
    s_plat.name = "r2mote_lite";
    s_plat.init = &platInit;
    s_plat.on_init_complete = &platOnInitComplete;
    s_plat.on_device_discovered = &platOnDeviceDiscovered;
    s_plat.on_device_connected = &platOnDeviceConnected;
    s_plat.on_device_disconnected = &platOnDeviceDisconnected;
    s_plat.on_device_ready = &platOnDeviceReady;
    s_plat.on_controller_data = &platOnControllerData;
    s_plat.get_property = &platGetProperty;
    s_plat.on_oob_event = &platOnOobEvent;
    return &s_plat;
}

void bluepadCpu0Task(void* /*arg*/) {
    // IMPORTANT: btstack_init(), uni_init(), and btstack_run_loop_execute() MUST all
    // execute on the same CPU0 FreeRTOS task so BTstack task notifications target CPU0.
    btstack_init();
    uni_platform_set_custom(getR2MoteLitePlatform());
    uni_init(0, nullptr);
    btstack_run_loop_execute();
    vTaskDelete(nullptr);
}

}  // namespace

bool startWirelessGamepadStackCpu0(const R2MoteConfig& initial_cfg) {
    ensureMutex();
    if (s_stack_started) {
        return true;
    }

    xSemaphoreTake(s_mutex, portMAX_DELAY);
    s_boot_cfg = initial_cfg;
    s_supervisor_cb_reg.callback = &onSupervisorMainThreadCallback;
    s_supervisor_cb_reg.context = nullptr;
    s_rumble_cb_reg.callback = &onRumbleMainThreadCallback;
    s_rumble_cb_reg.context = nullptr;
    xSemaphoreGive(s_mutex);

    const BaseType_t created = xTaskCreatePinnedToCore(
        &bluepadCpu0Task,
        "r2m_bp32_c0",
        8192,
        nullptr,
        5,
        &s_bp32_task,
        0 /* Pin strictly to CPU0 / PRO_CPU */);

    if (created != pdPASS) {
        ESP_LOGE(kTag, "Failed creating CPU0 Bluepad32 task");
        return false;
    }

    s_stack_started = true;
    return true;
}

GamepadState getLatestGamepadState(uint32_t now_ms, bool consume_clicks) {
    ensureMutex();
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    const GamepadState out = s_engine.getLatestState(now_ms, consume_clicks);
    xSemaphoreGive(s_mutex);
    return out;
}

bool triggerGamepadRumble(uint8_t weak_mag, uint8_t strong_mag, uint16_t duration_ms) {
#if defined(R2MOTE_ENABLE_RUMBLE) && (R2MOTE_ENABLE_RUMBLE == 0)
    (void)weak_mag;
    (void)strong_mag;
    (void)duration_ms;
    return false;
#else
    if (!s_stack_started || duration_ms == 0u) {
        return false;
    }

    ensureMutex();
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    if (!s_bt_ready || !s_engine.isBluetoothConnected() || s_engine.isUsbOverrideActive()) {
        xSemaphoreGive(s_mutex);
        return false;
    }

    s_pending_rumble.weak_mag = weak_mag;
    s_pending_rumble.strong_mag = strong_mag;
    s_pending_rumble.duration_ms = duration_ms;
    s_pending_rumble.pending = true;
    const bool need_post = !s_pending_rumble.cb_queued;
    s_pending_rumble.cb_queued = true;
    xSemaphoreGive(s_mutex);

    if (need_post) {
        btstack_run_loop_execute_on_main_thread(&s_rumble_cb_reg);
    }
    return true;
#endif
}

void setUsbGamepadOverride(bool active, const GamepadState* usb_state, uint32_t now_ms) {
    ensureMutex();
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    s_engine.setUsbGamepadOverride(active, usb_state, now_ms);
    xSemaphoreGive(s_mutex);
}

void notifyGamepadConfigUpdated(const R2MoteConfig& updated_cfg) {
    if (!s_stack_started) {
        return;
    }

    ensureMutex();
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    if (!s_bt_ready) {
        s_boot_cfg = updated_cfg;
        xSemaphoreGive(s_mutex);
        return;
    }
    s_pending_sync.updated_cfg = updated_cfg;
    s_pending_sync.has_cfg_update = true;
    const bool need_post = !s_pending_sync.cb_queued;
    s_pending_sync.cb_queued = true;
    xSemaphoreGive(s_mutex);

    if (need_post) {
        btstack_run_loop_execute_on_main_thread(&s_supervisor_cb_reg);
    }
}

void pollGamepadSupervisor(uint32_t now_ms, bool raw_pair_pressed, bool is_system_armed) {
    if (!s_stack_started) {
        return;
    }

    ensureMutex();
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    if (!s_bt_ready) {
        xSemaphoreGive(s_mutex);
        return;
    }
    s_pending_sync.now_ms = now_ms;
    s_pending_sync.raw_pair_pressed = raw_pair_pressed;
    s_pending_sync.is_system_armed = is_system_armed;
    s_pending_sync.has_tick = true;
    const bool need_post = !s_pending_sync.cb_queued;
    s_pending_sync.cb_queued = true;
    xSemaphoreGive(s_mutex);

    if (need_post) {
        btstack_run_loop_execute_on_main_thread(&s_supervisor_cb_reg);
    }
}

bool isGamepadPairingActive() {
    ensureMutex();
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    const bool active = s_engine.isPairingActive();
    xSemaphoreGive(s_mutex);
    return active;
}

bool consumeGamepadPairShortPress() {
    ensureMutex();
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    const bool had = s_engine.consumePairShortPress();
    xSemaphoreGive(s_mutex);
    return had;
}

}  // namespace r2mote::hal

#endif  // R2MOTE_ROLE_LITE
