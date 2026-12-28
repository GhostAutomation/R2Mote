#include "hal/hal_can_rx.h"

#ifdef R2MOTE_ROLE_RX

#include <cstring>

#include "driver/gpio.h"
#include "driver/twai.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "hal/hal_elrs_uart.h"
#include "hal/hal_gpio.h"
#include "hal/hal_ota_boot.h"
#include "pins_common.h"

namespace r2mote::hal {

namespace {

constexpr const char* kTag = "r2mote_can_rx";
constexpr uint32_t kCanBridgeTickMs = 2u;

SemaphoreHandle_t s_can_mutex = nullptr;
StaticSemaphore_t s_can_mutex_buf;
TaskHandle_t s_can_task = nullptr;

bool s_twai_installed = false;
bool s_twai_started = false;
bool s_task_started = false;
volatile bool s_suspended_for_lock = false;

uint16_t s_installed_kbps = 125u;
bool s_bus_off_recovering = false;
uint32_t s_bus_off_recoveries = 0u;
uint32_t s_last_bus_off_log_ms = 0u;

R2MoteConfig s_cfg{};
RxCanBridgeEngine s_bridge{};

void ensureCanMutex() {
    if (s_can_mutex == nullptr) {
        s_can_mutex = xSemaphoreCreateMutexStatic(&s_can_mutex_buf);
    }
}

twai_timing_config_t timingConfigForKbps(uint16_t kbps) {
    switch (kbps) {
        case 250u: {
            const twai_timing_config_t t = TWAI_TIMING_CONFIG_250KBITS();
            return t;
        }
        case 500u: {
            const twai_timing_config_t t = TWAI_TIMING_CONFIG_500KBITS();
            return t;
        }
        case 1000u: {
            const twai_timing_config_t t = TWAI_TIMING_CONFIG_1MBITS();
            return t;
        }
        case 125u:
        default: {
            const twai_timing_config_t t = TWAI_TIMING_CONFIG_125KBITS();
            return t;
        }
    }
}

uint16_t sanitizeCanKbps(uint16_t kbps) {
    if (kbps == 125u || kbps == 250u || kbps == 500u || kbps == 1000u) {
        return kbps;
    }
    return 125u;
}

bool installAndStartTwaiLocked(uint16_t kbps) {
    const uint16_t valid_kbps = sanitizeCanKbps(kbps);
    if (s_twai_installed) {
        if (s_twai_started) {
            (void)twai_stop();
            s_twai_started = false;
        }
        (void)twai_driver_uninstall();
        s_twai_installed = false;
    }

    twai_general_config_t g_cfg = TWAI_GENERAL_CONFIG_DEFAULT(
        static_cast<gpio_num_t>(PIN_CAN_TX),
        static_cast<gpio_num_t>(PIN_CAN_RX),
        TWAI_MODE_NORMAL);
    g_cfg.tx_queue_len = 16;
    g_cfg.rx_queue_len = 32;
    g_cfg.alerts_enabled = TWAI_ALERT_BUS_OFF |
                           TWAI_ALERT_BUS_RECOVERED |
                           TWAI_ALERT_ERR_PASS |
                           TWAI_ALERT_TX_FAILED;

    const twai_timing_config_t t_cfg = timingConfigForKbps(valid_kbps);
    const twai_filter_config_t f_cfg = TWAI_FILTER_CONFIG_ACCEPT_ALL();

    if (twai_driver_install(&g_cfg, &t_cfg, &f_cfg) != ESP_OK) {
        ESP_LOGE(kTag, "twai_driver_install(%u kbps) failed", static_cast<unsigned>(valid_kbps));
        lockRxOutputsInFailsafe();
        return false;
    }
    s_twai_installed = true;

    if (twai_start() != ESP_OK) {
        ESP_LOGE(kTag, "twai_start(%u kbps) failed", static_cast<unsigned>(valid_kbps));
        (void)twai_driver_uninstall();
        s_twai_installed = false;
        lockRxOutputsInFailsafe();
        return false;
    }

    s_twai_started = true;
    s_installed_kbps = valid_kbps;
    s_bus_off_recovering = false;
    ESP_LOGI(kTag,
             "Started TWAI CAN bridge on TX=GPIO%d / RX=GPIO%d @ %u kbps",
             PIN_CAN_TX,
             PIN_CAN_RX,
             static_cast<unsigned>(valid_kbps));
    return true;
}

void pollBusOffRecoveryLocked(uint32_t now_ms) {
    if (!s_twai_installed) {
        return;
    }

    twai_status_info_t st = {};
    if (twai_get_status_info(&st) != ESP_OK) {
        return;
    }

    if (st.state == TWAI_STATE_BUS_OFF) {
        if (!s_bus_off_recovering) {
            if (twai_initiate_recovery() == ESP_OK) {
                s_bus_off_recovering = true;
                ++s_bus_off_recoveries;
                if (static_cast<uint32_t>(now_ms - s_last_bus_off_log_ms) >= 1000u) {
                    s_last_bus_off_log_ms = now_ms;
                    ESP_LOGW(kTag,
                             "TWAI entered BUS_OFF (tx_err=%u, rx_err=%u); initiated automatic recovery #%u",
                             static_cast<unsigned>(st.tx_error_counter),
                             static_cast<unsigned>(st.rx_error_counter),
                             static_cast<unsigned>(s_bus_off_recoveries));
                }
            }
        }
    } else if (st.state == TWAI_STATE_STOPPED && s_bus_off_recovering) {
        if (twai_start() == ESP_OK) {
            s_bus_off_recovering = false;
            s_twai_started = true;
            s_bridge.requestBoardAnnounce();
            ESP_LOGI(kTag, "TWAI BUS_OFF recovery completed; restarted CAN node & queued 0x010 announce");
        }
    } else if (st.state == TWAI_STATE_RUNNING) {
        s_bus_off_recovering = false;
        s_twai_started = true;
    }
}

void drainTwaiRxLocked(uint32_t now_ms) {
    if (!s_twai_installed || !s_twai_started || s_bus_off_recovering) {
        return;
    }

    twai_message_t rx_msg = {};
    int budget = 32;
    while (budget-- > 0 && twai_receive(&rx_msg, 0) == ESP_OK) {
        if (rx_msg.extd) {
            continue;  // Ignore 29-bit extended frames on C2B5 11-bit CAN 2.0A bus
        }
        Can20AFrame frame{};
        frame.id = static_cast<uint16_t>(rx_msg.identifier & 0x7FFu);
        frame.rtr = (rx_msg.rtr != 0);
        frame.dlc = (rx_msg.data_length_code <= 8u) ? rx_msg.data_length_code : 8u;
        std::memcpy(frame.data, rx_msg.data, frame.dlc);
        s_bridge.onCanFrameReceived(frame, now_ms);
    }
}

bool transmitTwaiFrameLocked(const Can20AFrame& frame, void* /*user_ctx*/) {
    if (!s_twai_installed || !s_twai_started || s_bus_off_recovering || s_suspended_for_lock) {
        return false;
    }

    twai_message_t tx_msg = {};
    tx_msg.identifier = frame.id & 0x7FFu;
    tx_msg.extd = 0;
    tx_msg.rtr = frame.rtr ? 1 : 0;
    tx_msg.data_length_code = (frame.dlc <= 8u) ? frame.dlc : 8u;
    std::memcpy(tx_msg.data, frame.data, tx_msg.data_length_code);

    return twai_transmit(&tx_msg, 0) == ESP_OK;
}

void rxCanBridgeCpu1Task(void* /*arg*/) {
    TickType_t last_wake = xTaskGetTickCount();

    while (true) {
        if (s_suspended_for_lock) {
            vTaskDelay(pdMS_TO_TICKS(50));
            last_wake = xTaskGetTickCount();
            continue;
        }

        const uint32_t now_ms = millis32();
        const CrsfRxControlSnapshot crsf_snap =
            getLatestElrsRxControlSnapshot(now_ms, /*consume_clicks=*/true);

        bool push_telem = false;
        DroidTelemetryState telem_copy{};

        ensureCanMutex();
        xSemaphoreTake(s_can_mutex, portMAX_DELAY);

        pollBusOffRecoveryLocked(now_ms);
        drainTwaiRxLocked(now_ms);
        s_bridge.tick(now_ms, crsf_snap, &transmitTwaiFrameLocked, nullptr);

        if (s_bridge.consumeTelemetryDirty()) {
            telem_copy = s_bridge.telemetry();
            push_telem = true;
        }

        xSemaphoreGive(s_can_mutex);

        if (push_telem) {
            updateRxDroidTelemetry(telem_copy);
        }

        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(kCanBridgeTickMs));
    }
}

}  // namespace

bool startRxCanBridgeTaskCpu1(const R2MoteConfig& initial_cfg) {
    ensureCanMutex();
    if (s_task_started) {
        return true;
    }

    const uint32_t now_ms = millis32();
    DroidTelemetryState init_telem{};

    xSemaphoreTake(s_can_mutex, portMAX_DELAY);
    s_cfg = initial_cfg;
    s_suspended_for_lock = false;
    s_bridge.init(initial_cfg, now_ms);
    (void)s_bridge.consumeTelemetryDirty();
    init_telem = s_bridge.telemetry();
    const bool twai_ok = installAndStartTwaiLocked(initial_cfg.can_kbps);
    xSemaphoreGive(s_can_mutex);

    updateRxDroidTelemetry(init_telem);

    const BaseType_t created = xTaskCreatePinnedToCore(
        &rxCanBridgeCpu1Task,
        "r2m_can_c1",
        4096,
        nullptr,
        5 /* Priority 5 on CPU1: right below 333 Hz CRSF (6), above Supervisor (3) */,
        &s_can_task,
        1 /* Pin strictly to CPU1 / APP_CPU */);

    if (created != pdPASS) {
        ESP_LOGE(kTag, "Failed creating CPU1 CAN bridge task");
        return false;
    }

    s_task_started = true;
    return twai_ok;
}

void notifyRxCanConfigUpdated(const R2MoteConfig& updated_cfg) {
    ensureCanMutex();
    xSemaphoreTake(s_can_mutex, portMAX_DELAY);
    const uint16_t new_kbps = sanitizeCanKbps(updated_cfg.can_kbps);
    s_cfg = updated_cfg;
    s_bridge.applyConfig(updated_cfg, millis32());

    if (s_twai_installed && !s_suspended_for_lock &&
        new_kbps != s_installed_kbps && s_bridge.failsafeActive()) {
        (void)installAndStartTwaiLocked(new_kbps);
        s_bridge.requestBoardAnnounce();
    }
    xSemaphoreGive(s_can_mutex);
}

void notifyRxCanPowerRail(uint16_t rx_vin_mv) {
    if (!s_task_started) {
        return;
    }
    bool push = false;
    DroidTelemetryState copy{};

    ensureCanMutex();
    xSemaphoreTake(s_can_mutex, portMAX_DELAY);
    s_bridge.setRxVinMillivolts(rx_vin_mv, millis32());
    if (s_bridge.consumeTelemetryDirty()) {
        copy = s_bridge.telemetry();
        push = true;
    }
    xSemaphoreGive(s_can_mutex);

    if (push) {
        updateRxDroidTelemetry(copy);
    }
}

void syncRxCanBridgeHealth(uint32_t /*now_ms*/,
                           SystemHealthState* out_health,
                           RxCanRuntimeStatus* out_rx_status) {
    if (!s_task_started) {
        if (out_rx_status != nullptr) {
            *out_rx_status = RxCanRuntimeStatus{};
        }
        return;
    }

    ensureCanMutex();
    xSemaphoreTake(s_can_mutex, portMAX_DELAY);

    RxCanRuntimeStatus st{};
    st.twai_running = s_twai_installed && s_twai_started && !s_bus_off_recovering;
    st.bus_off_recovering = s_bus_off_recovering;
    st.phase = s_bridge.phase();
    st.failsafe_active = s_bridge.failsafeActive();
    st.anti_lurch_hold = s_bridge.antiLurchHoldActive();
    st.ever_linked = s_bridge.everLinked();
    st.bus_off_recoveries = s_bus_off_recoveries;
    const bool rf_ok = (out_health != nullptr) ? out_health->rf_linked : false;
    st.recommended_led = s_bridge.recommendedLedPattern(rf_ok);

    if (out_health != nullptr) {
        out_health->failsafe_active = st.failsafe_active;
        out_health->armed = s_bridge.motionUnlocked();
        out_health->telemetry = s_bridge.telemetry();
    }
    if (out_rx_status != nullptr) {
        *out_rx_status = st;
    }

    xSemaphoreGive(s_can_mutex);
}

void stopRxCanBridgeForFailsafeLock() {
    ensureCanMutex();
    xSemaphoreTake(s_can_mutex, portMAX_DELAY);
    s_suspended_for_lock = true;
    if (s_twai_installed) {
        if (s_twai_started) {
            (void)twai_stop();
            s_twai_started = false;
        }
        (void)twai_driver_uninstall();
        s_twai_installed = false;
    }
    lockRxOutputsInFailsafe();
    xSemaphoreGive(s_can_mutex);
}

}  // namespace r2mote::hal

#endif  // R2MOTE_ROLE_RX
