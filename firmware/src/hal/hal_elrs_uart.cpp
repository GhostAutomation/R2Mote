#include "hal/hal_elrs_uart.h"

#include <cstring>

#include "driver/uart.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "hal/hal_can_rx.h"
#include "hal/hal_gamepad_lite.h"
#include "hal/hal_gpio.h"
#include "hal/hal_ota_boot.h"
#include "pins_common.h"
#include "r2mote_crsf_frames.h"
#include "r2mote_crsf_link.h"
#include "r2mote_rumble.h"

namespace r2mote::hal {

namespace {

constexpr const char* kTag = "r2mote_elrs";
constexpr uart_port_t kElrsUartPort = UART_NUM_1;

SemaphoreHandle_t s_elrs_mutex = nullptr;
StaticSemaphore_t s_elrs_mutex_buf;
TaskHandle_t s_crsf_task = nullptr;

bool s_uart1_ready = false;
bool s_engine_ready = false;
bool s_task_started = false;
volatile bool s_passthrough_active = false;

R2MoteConfig s_cfg{};
CrsfLinkEngine s_crsf_engine{};
uint16_t s_power_rail_mv = 0;
uint8_t s_lite_battery_pct = 0;
uint16_t s_lite_pro_aux[3] = {
    CrsfConst::kChannelMid,
    CrsfConst::kChannelMid,
    CrsfConst::kChannelMid,
};

#ifdef R2MOTE_ROLE_LITE
RumbleEngine s_rumble_engine{};
#endif

ElrsWifiTriggerHook s_wifi_hook = nullptr;

void ensureElrsMutex() {
    if (s_elrs_mutex == nullptr) {
        s_elrs_mutex = xSemaphoreCreateMutexStatic(&s_elrs_mutex_buf);
    }
}

void uart1EmitFrame(const uint8_t* data, size_t len, void* /*user_ctx*/) {
    if (!s_uart1_ready || s_passthrough_active || data == nullptr || len == 0u) {
        return;
    }
    uart_write_bytes(kElrsUartPort, data, len);
}

void drainUart1IntoEngineLocked(uint32_t now_ms) {
    if (!s_uart1_ready || s_passthrough_active) {
        return;
    }
    uint8_t rx_buf[128];
    while (true) {
        const int n = uart_read_bytes(kElrsUartPort, rx_buf, sizeof(rx_buf), 0);
        if (n <= 0) {
            break;
        }
        s_crsf_engine.feedRxBytes(rx_buf, static_cast<size_t>(n), now_ms, &uart1EmitFrame, nullptr);
    }
}

#ifdef R2MOTE_ROLE_LITE
bool dispatchHalRumbleCallback(uint8_t weak_mag,
                               uint8_t strong_mag,
                               uint16_t duration_ms,
                               void* /*user_ctx*/) {
    return triggerGamepadRumble(weak_mag, strong_mag, duration_ms);
}
#endif

bool defaultDiscoveredWifiHook() {
    if (!initElrsUart1(CrsfConst::kBaudRate)) {
        return false;
    }

    uint8_t frame[8] = {};
    size_t len = 0u;
    uint8_t field_id = CrsfConst::kDefaultElrsTxWifiFieldId;

    ensureElrsMutex();
    xSemaphoreTake(s_elrs_mutex, portMAX_DELAY);
    if (s_engine_ready) {
        field_id = s_crsf_engine.paramConfigurator().discoveredWifiFieldId();
        len = s_crsf_engine.buildTxWifiTriggerFrame(frame);
    } else {
        len = buildCrsfElrsTxWifiFrame(frame);
    }
    const int written = (!s_passthrough_active)
                            ? uart_write_bytes(kElrsUartPort, frame, len)
                            : -1;
    xSemaphoreGive(s_elrs_mutex);

    ESP_LOGI(kTag,
             "Sent CRSF 0x2D ELRS TX Wi-Fi trigger (field=0x%02X, %d B)",
             static_cast<unsigned>(field_id != 0u ? field_id : CrsfConst::kDefaultElrsTxWifiFieldId),
             written);
    return written == static_cast<int>(len);
}

void crsfLinkCpu1Task(void* /*arg*/) {
    TickType_t last_wake = xTaskGetTickCount();
    bool logged_param_done = false;

    while (true) {
        if (s_passthrough_active) {
            vTaskDelay(pdMS_TO_TICKS(50));
            last_wake = xTaskGetTickCount();
            continue;
        }

        const uint32_t now_ms = millis32();

#ifdef R2MOTE_ROLE_LITE
        const GamepadState gp = getLatestGamepadState(now_ms, /*consume_clicks=*/true);
#endif

        ensureElrsMutex();
        xSemaphoreTake(s_elrs_mutex, portMAX_DELAY);

        drainUart1IntoEngineLocked(now_ms);

#ifdef R2MOTE_ROLE_LITE
        s_crsf_engine.tick(now_ms, &gp, s_lite_pro_aux, &uart1EmitFrame, nullptr);

        RumbleInputSnapshot rmb_in{};
        rmb_in.gamepad_connected = gp.connected;
        rmb_in.gamepad_battery_pct = gp.battery_pct;
        rmb_in.lite_power_rail_mv = s_power_rail_mv;
        rmb_in.lite_battery_pct = s_lite_battery_pct;
        rmb_in.rf_linked = s_crsf_engine.rfLinked();
        rmb_in.telemetry = s_crsf_engine.telemetry();
        rmb_in.telemetry_valid = (rmb_in.telemetry.last_update_ms != 0u);
        (void)s_rumble_engine.tick(now_ms, s_cfg, rmb_in, &dispatchHalRumbleCallback, nullptr, nullptr);
#else
        // Keep RX ADC_PWR (GPIO34 11:1 divider) rxVin_mV synchronized in outbound 0x5203 & 0x08
        if (s_power_rail_mv > 0u && s_crsf_engine.telemetry().rx_vin_mv != s_power_rail_mv) {
            DroidTelemetryState cur = s_crsf_engine.telemetry();
            cur.rx_vin_mv = s_power_rail_mv;
            s_crsf_engine.setRxDroidTelemetry(cur);
        }
        s_crsf_engine.tick(now_ms, nullptr, nullptr, &uart1EmitFrame, nullptr);
#endif

        if (!logged_param_done) {
            const auto st = s_crsf_engine.paramConfigurator().state();
            if (st == ElrsParamConfigState::Completed) {
                logged_param_done = true;
                ESP_LOGI(kTag,
                         "ELRS v4 module '%s' configured (%u fields, %u param writes, wifi_id=0x%02X)",
                         s_crsf_engine.paramConfigurator().deviceName(),
                         static_cast<unsigned>(s_crsf_engine.paramConfigurator().totalFields()),
                         static_cast<unsigned>(s_crsf_engine.paramConfigurator().writesIssued()),
                         static_cast<unsigned>(s_crsf_engine.paramConfigurator().discoveredWifiFieldId()));
            } else if (st == ElrsParamConfigState::ModuleAbsent) {
                logged_param_done = true;
                ESP_LOGW(kTag, "No ELRS module responded on UART1 at boot; continuing non-blocking");
            }
        }

        xSemaphoreGive(s_elrs_mutex);

        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(CrsfConst::kUplinkPeriodMs));
    }
}

}  // namespace

bool initElrsUart1(uint32_t baud_rate) {
    ensureElrsMutex();
    if (s_uart1_ready) {
        uart_set_baudrate(kElrsUartPort, baud_rate);
        return true;
    }

    uart_config_t cfg = {};
    cfg.baud_rate = static_cast<int>(baud_rate);
    cfg.data_bits = UART_DATA_8_BITS;
    cfg.parity = UART_PARITY_DISABLE;
    cfg.stop_bits = UART_STOP_BITS_1;
    cfg.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
#ifdef UART_SCLK_DEFAULT
    cfg.source_clk = UART_SCLK_DEFAULT;
#else
    cfg.source_clk = UART_SCLK_APB;
#endif

    if (uart_driver_install(kElrsUartPort, 1024, 1024, 0, nullptr, 0) != ESP_OK) {
        ESP_LOGE(kTag, "uart_driver_install(UART1) failed");
        return false;
    }
    if (uart_param_config(kElrsUartPort, &cfg) != ESP_OK) {
        ESP_LOGE(kTag, "uart_param_config(UART1) failed");
        return false;
    }
    if (uart_set_pin(kElrsUartPort, PIN_ELRS_TX, PIN_ELRS_RX,
                     UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE) != ESP_OK) {
        ESP_LOGE(kTag, "uart_set_pin(UART1) failed");
        return false;
    }

    s_uart1_ready = true;
    return true;
}

bool startElrsCrsfLinkTaskCpu1(const R2MoteConfig& initial_cfg) {
    ensureElrsMutex();
    if (!initElrsUart1(CrsfConst::kBaudRate)) {
        return false;
    }
    if (s_task_started) {
        return true;
    }

    xSemaphoreTake(s_elrs_mutex, portMAX_DELAY);
    s_cfg = initial_cfg;
    s_crsf_engine.init(activeCompiledRole(), initial_cfg, millis32());
#ifdef R2MOTE_ROLE_LITE
    s_rumble_engine.reset();
#endif
    s_engine_ready = true;
    if (s_wifi_hook == nullptr) {
        s_wifi_hook = &defaultDiscoveredWifiHook;
    }
    xSemaphoreGive(s_elrs_mutex);

    const BaseType_t created = xTaskCreatePinnedToCore(
        &crsfLinkCpu1Task,
        "r2m_crsf_c1",
        6144,
        nullptr,
        6 /* Real-time 333 Hz CRSF priority on CPU1 */,
        &s_crsf_task,
        1 /* Pin strictly to CPU1 / APP_CPU */);

    if (created != pdPASS) {
        ESP_LOGE(kTag, "Failed creating CPU1 CRSF link task");
        return false;
    }

    s_task_started = true;
    return true;
}

void pollElrsManagementInMaintenance(uint32_t now_ms, const R2MoteConfig& cfg) {
    if (!s_uart1_ready || s_passthrough_active) {
        return;
    }
    ensureElrsMutex();
    xSemaphoreTake(s_elrs_mutex, portMAX_DELAY);
    if (!s_engine_ready) {
        s_cfg = cfg;
        s_crsf_engine.init(activeCompiledRole(), cfg, now_ms);
        s_engine_ready = true;
        if (s_wifi_hook == nullptr) {
            s_wifi_hook = &defaultDiscoveredWifiHook;
        }
    }

    drainUart1IntoEngineLocked(now_ms);

    // Poll boot parameter discovery only (never emit 333 Hz 0x16 RC frames in Maintenance Mode)
    uint8_t frame[CrsfConst::kMaxFrameSize] = {};
    const size_t n = const_cast<ElrsParamConfigurator&>(s_crsf_engine.paramConfigurator()).poll(now_ms, frame);
    if (n > 0u) {
        uart1EmitFrame(frame, n, nullptr);
    }
    xSemaphoreGive(s_elrs_mutex);
}

void notifyElrsConfigUpdated(const R2MoteConfig& updated_cfg) {
    ensureElrsMutex();
    xSemaphoreTake(s_elrs_mutex, portMAX_DELAY);
    s_cfg = updated_cfg;
    if (s_engine_ready) {
        s_crsf_engine.applyConfig(updated_cfg, millis32());
    }
    xSemaphoreGive(s_elrs_mutex);
}

void notifyElrsPowerRail(uint16_t power_rail_mv, uint8_t lite_battery_pct) {
    ensureElrsMutex();
    xSemaphoreTake(s_elrs_mutex, portMAX_DELAY);
    s_power_rail_mv = power_rail_mv;
    s_lite_battery_pct = lite_battery_pct;
    xSemaphoreGive(s_elrs_mutex);
}

void syncElrsHealthSnapshot(uint32_t now_ms, SystemHealthState* out_health) {
    if (out_health == nullptr) {
        return;
    }
    ensureElrsMutex();
    xSemaphoreTake(s_elrs_mutex, portMAX_DELAY);
    if (s_engine_ready) {
#ifdef R2MOTE_ROLE_RX
        const CrsfRxControlSnapshot rx_snap =
            s_crsf_engine.getRxControlSnapshot(now_ms, /*consume_clicks=*/false);
        out_health->rf_linked = rx_snap.rf_linked;
        out_health->rf_lq_pct = rx_snap.rf_lq_pct;
        out_health->rf_rssi_dbm = rx_snap.rf_rssi_dbm;
        out_health->failsafe_active = rx_snap.failsafe_active;
        out_health->armed = !rx_snap.failsafe_active && rx_snap.gamepad.armed;
        out_health->gamepad = rx_snap.gamepad;
        out_health->telemetry = s_crsf_engine.telemetry();
#else
        (void)s_crsf_engine.rxFailsafeActive(now_ms);
        out_health->rf_linked = s_crsf_engine.rfLinked();
        out_health->rf_lq_pct = s_crsf_engine.rfLqPct();
        out_health->rf_rssi_dbm = s_crsf_engine.rfRssiDbm();
        out_health->failsafe_active = !(out_health->gamepad.armed && out_health->rf_linked);
        out_health->telemetry = s_crsf_engine.telemetry();
#endif
    }
    xSemaphoreGive(s_elrs_mutex);
}

CrsfRxControlSnapshot getLatestElrsRxControlSnapshot(uint32_t now_ms, bool consume_clicks) {
    ensureElrsMutex();
    xSemaphoreTake(s_elrs_mutex, portMAX_DELAY);
    CrsfRxControlSnapshot snap{};
    if (s_engine_ready) {
        snap = s_crsf_engine.getRxControlSnapshot(now_ms, consume_clicks);
    }
    xSemaphoreGive(s_elrs_mutex);
    return snap;
}

void updateRxDroidTelemetry(const DroidTelemetryState& telemetry) {
    ensureElrsMutex();
    xSemaphoreTake(s_elrs_mutex, portMAX_DELAY);
    DroidTelemetryState merged = telemetry;
    if (merged.rx_vin_mv == 0u && s_power_rail_mv > 0u) {
        merged.rx_vin_mv = s_power_rail_mv;
    }
    if (s_engine_ready) {
        s_crsf_engine.setRxDroidTelemetry(merged);
    }
    xSemaphoreGive(s_elrs_mutex);
}

void markRxCustomTelemetrySlotsDirty(bool custom0, bool custom1) {
    ensureElrsMutex();
    xSemaphoreTake(s_elrs_mutex, portMAX_DELAY);
    if (s_engine_ready) {
        s_crsf_engine.markRxCustomTelemetryDirty(custom0, custom1);
    }
    xSemaphoreGive(s_elrs_mutex);
}

DroidTelemetryState getLatestDroidTelemetryState() {
    ensureElrsMutex();
    xSemaphoreTake(s_elrs_mutex, portMAX_DELAY);
    const DroidTelemetryState copy = s_engine_ready ? s_crsf_engine.telemetry() : DroidTelemetryState{};
    xSemaphoreGive(s_elrs_mutex);
    return copy;
}

void setLiteProAuxChannels(const uint16_t pro_aux[3]) {
    if (pro_aux == nullptr) {
        return;
    }
    ensureElrsMutex();
    xSemaphoreTake(s_elrs_mutex, portMAX_DELAY);
    s_lite_pro_aux[0] = pro_aux[0];
    s_lite_pro_aux[1] = pro_aux[1];
    s_lite_pro_aux[2] = pro_aux[2];
    xSemaphoreGive(s_elrs_mutex);
}

void registerElrsWifiTriggerHook(ElrsWifiTriggerHook hook) {
    ensureElrsMutex();
    xSemaphoreTake(s_elrs_mutex, portMAX_DELAY);
    s_wifi_hook = hook;
    xSemaphoreGive(s_elrs_mutex);
}

bool sendElrsRxBindCommand() {
    if (!initElrsUart1(CrsfConst::kBaudRate)) {
        return false;
    }
    uint8_t frame[9] = {};
#ifdef R2MOTE_ROLE_LITE
    const uint8_t dest = CrsfConst::kAddrTransmitter;  // 0xEE Internal RX_AS_TX
#else
    const uint8_t dest = CrsfConst::kAddrReceiver;     // 0xEC Standard RX
#endif
    const size_t n = buildCrsfRxBindFrame(frame, dest);

    ensureElrsMutex();
    xSemaphoreTake(s_elrs_mutex, portMAX_DELAY);
    const int written = (!s_passthrough_active)
                            ? uart_write_bytes(kElrsUartPort, frame, n)
                            : -1;
    xSemaphoreGive(s_elrs_mutex);

    ESP_LOGI(kTag, "Sent 9-byte CRSF RX_BIND frame to 0x%02X (%d B)", dest, written);
    return written == static_cast<int>(n);
}

bool triggerElrsTxWifiMode() {
    ElrsWifiTriggerHook hook = nullptr;
    ensureElrsMutex();
    xSemaphoreTake(s_elrs_mutex, portMAX_DELAY);
    hook = s_wifi_hook;
    xSemaphoreGive(s_elrs_mutex);

    if (hook != nullptr) {
        return hook();
    }
    return defaultDiscoveredWifiHook();
}

[[noreturn]] void enterElrsUsbPassthroughForever() {
    stopRxCanBridgeForFailsafeLock();
    lockRxOutputsInFailsafe();
    initElrsUart1(CrsfConst::kBaudRate);

    // Pause CPU1 333 Hz CRSF task before touching UART1 so no RC/telemetry frame collides with esptool-js
    ensureElrsMutex();
    xSemaphoreTake(s_elrs_mutex, portMAX_DELAY);
    s_passthrough_active = true;
    xSemaphoreGive(s_elrs_mutex);

    // Flush any pending 115,200 WebSerial response before switching UART0 to 420,000 baud
    uart_wait_tx_done(UART_NUM_0, pdMS_TO_TICKS(100));
    uart_set_baudrate(UART_NUM_0, CrsfConst::kBaudRate);
    uart_flush_input(UART_NUM_0);
    uart_flush_input(kElrsUartPort);

    // Send CRSF 'b','l' reboot-to-bootloader command to attached TARGET_RX module
    uint8_t bl_frame[6] = {};
    const size_t bl_len = buildCrsfBootloaderFrame(bl_frame);
    uart_write_bytes(kElrsUartPort, bl_frame, bl_len);
    uart_wait_tx_done(kElrsUartPort, pdMS_TO_TICKS(20));

    uint8_t buf[256];
    uint32_t last_led_ms = millis32();
    bool led_on = true;

    while (true) {
        const int from_usb = uart_read_bytes(UART_NUM_0, buf, sizeof(buf), 0);
        if (from_usb > 0) {
            uart_write_bytes(kElrsUartPort, buf, static_cast<size_t>(from_usb));
        }

        const int from_elrs = uart_read_bytes(kElrsUartPort, buf, sizeof(buf), pdMS_TO_TICKS(1));
        if (from_elrs > 0) {
            uart_write_bytes(UART_NUM_0, buf, static_cast<size_t>(from_elrs));
        }

        const uint32_t now = millis32();
        if (static_cast<uint32_t>(now - last_led_ms) >= 80u) {
            last_led_ms = now;
            led_on = !led_on;
            setStatusLedLevel(led_on);
        }
    }
}

}  // namespace r2mote::hal
