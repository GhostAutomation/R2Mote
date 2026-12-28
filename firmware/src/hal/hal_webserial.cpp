#include "hal/hal_webserial.h"

#include <cstring>

#include "driver/uart.h"
#include "esp_log.h"
#include "hal/hal_can_rx.h"
#include "hal/hal_display.h"
#include "hal/hal_elrs_uart.h"
#include "hal/hal_gamepad_lite.h"
#include "hal/hal_nvs.h"
#include "hal/hal_ota_boot.h"
#include "pins_common.h"
#include "r2mote_protocol.h"

namespace r2mote::hal {

namespace {

constexpr uart_port_t kWebSerialPort = UART_NUM_0;
bool s_uart0_ready = false;
char s_line_buf[kWebSerialMaxLineLen] = {};
size_t s_line_len = 0;
bool s_line_overflow = false;

void processCompletedLine(const char* line, const SystemHealthState& current_status) {
    static ProtocolDispatchContext s_ctx{};
    static ProtocolDispatchResult s_res{};

    s_ctx = ProtocolDispatchContext{};
    populateFirmwareInfo(current_status.mode, &s_ctx.info);
    s_ctx.current_config = getActiveConfig();
    s_ctx.status = current_status;

    dispatchWebSerialLine(line, s_ctx, &s_res);
    ProtocolDispatchResult& res = s_res;
    if (!res.handled) {
        return;
    }

    if (res.ok && res.action == ProtocolAction::SaveConfig) {
        if (!updateActiveConfigAndPersist(res.updated_config)) {
            const char* err_json =
                "{\"ok\":false,\"cmd\":\"SET_CONFIG\",\"error\":\"nvs_write_failed\"}";
            char err_frame[160] = {};
            if (formatWebSerialFrame(err_json, err_frame, sizeof(err_frame))) {
                uart_write_bytes(kWebSerialPort, err_frame, std::strlen(err_frame));
            }
            return;
        }
        // Apply deadzone, axis inversion, Convention Lock, rumble toggles, ELRS, CAN, & OSD live
        notifyGamepadConfigUpdated(res.updated_config);
        notifyElrsConfigUpdated(res.updated_config);
        notifyRxCanConfigUpdated(res.updated_config);
        notifyDisplayConfigUpdated(res.updated_config);
    }

    if (res.ok && res.action == ProtocolAction::TriggerElrsWifi) {
        triggerElrsTxWifiMode();
    }

    if (res.ok && res.action == ProtocolAction::TestRumble) {
        (void)triggerGamepadRumble(res.rumble_weak, res.rumble_strong, res.rumble_duration_ms);
    }

    uart_write_bytes(kWebSerialPort, res.framed_line, std::strlen(res.framed_line));

    if (!res.ok) {
        return;
    }

    switch (res.action) {
        case ProtocolAction::EnterMaintenance:
            uart_wait_tx_done(kWebSerialPort, pdMS_TO_TICKS(50));
            rebootIntoMaintenanceModeNow(MaintenanceEntryReason::WebSerialCommand);
            break;

        case ProtocolAction::EnterElrsPassthrough:
            enterElrsUsbPassthroughForever();
            break;

        case ProtocolAction::RebootNormal:
            uart_wait_tx_done(kWebSerialPort, pdMS_TO_TICKS(50));
            rebootNormalNow();
            break;

        case ProtocolAction::None:
        case ProtocolAction::SaveConfig:
        case ProtocolAction::TriggerElrsWifi:
        case ProtocolAction::TestRumble:
            break;
    }
}

}  // namespace

bool initWebSerialUart0(uint32_t baud_rate) {
    if (s_uart0_ready) {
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

    if (uart_driver_install(kWebSerialPort, 2048, 2048, 0, nullptr, 0) != ESP_OK) {
        return false;
    }
    if (uart_param_config(kWebSerialPort, &cfg) != ESP_OK) {
        return false;
    }
    if (uart_set_pin(kWebSerialPort, PIN_USB_TXD0, PIN_USB_RXD0,
                     UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE) != ESP_OK) {
        return false;
    }

    s_uart0_ready = true;
    return true;
}

void pollWebSerialUart0(const SystemHealthState& current_status) {
    if (!s_uart0_ready) {
        return;
    }

    uint8_t rx_chunk[128];
    while (true) {
        const int n = uart_read_bytes(kWebSerialPort, rx_chunk, sizeof(rx_chunk), 0);
        if (n <= 0) {
            break;
        }
        for (int i = 0; i < n; ++i) {
            const char c = static_cast<char>(rx_chunk[i]);
            if (c == '\n' || c == '\r') {
                if (s_line_overflow) {
                    s_line_overflow = false;
                    s_line_len = 0;
                    const char* err_json =
                        "{\"ok\":false,\"error\":\"line_too_long\"}";
                    char err_frame[128] = {};
                    if (formatWebSerialFrame(err_json, err_frame, sizeof(err_frame))) {
                        uart_write_bytes(kWebSerialPort, err_frame, std::strlen(err_frame));
                    }
                    continue;
                }
                if (s_line_len > 0) {
                    s_line_buf[s_line_len] = '\0';
                    processCompletedLine(s_line_buf, current_status);
                    s_line_len = 0;
                }
            } else if (!s_line_overflow) {
                if (s_line_len + 1 < sizeof(s_line_buf)) {
                    s_line_buf[s_line_len++] = c;
                } else {
                    s_line_overflow = true;
                }
            }
        }
    }
}

}  // namespace r2mote::hal
