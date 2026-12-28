#include "hal/hal_elrs_uart.h"

#include "driver/uart.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal/hal_gpio.h"
#include "hal/hal_ota_boot.h"
#include "pins_common.h"
#include "r2mote_crsf_frames.h"

namespace r2mote::hal {

namespace {

constexpr const char* kTag = "r2mote_elrs";
constexpr uart_port_t kElrsUartPort = UART_NUM_1;
bool s_uart1_ready = false;
ElrsWifiTriggerHook s_wifi_hook = nullptr;

}  // namespace

bool initElrsUart1(uint32_t baud_rate) {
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

void registerElrsWifiTriggerHook(ElrsWifiTriggerHook hook) {
    s_wifi_hook = hook;
}

bool sendElrsRxBindCommand() {
    if (!initElrsUart1(420000u)) {
        return false;
    }
    uint8_t frame[9] = {};
#ifdef R2MOTE_ROLE_LITE
    const uint8_t dest = 0xEEu;  // Internal RX_AS_TX CRSF transmitter endpoint
#else
    const uint8_t dest = 0xECu;  // Standard CRSF receiver endpoint
#endif
    const size_t n = buildCrsfRxBindFrame(frame, dest);
    const int written = uart_write_bytes(kElrsUartPort, frame, n);
    ESP_LOGI(kTag, "Sent 9-byte CRSF RX_BIND frame to 0x%02X (%d B)", dest, written);
    return written == static_cast<int>(n);
}

bool triggerElrsTxWifiMode() {
    if (s_wifi_hook != nullptr) {
        return s_wifi_hook();
    }
    if (!initElrsUart1(420000u)) {
        return false;
    }
    uint8_t frame[8] = {};
    const size_t n = buildCrsfElrsTxWifiFrame(frame);
    const int written = uart_write_bytes(kElrsUartPort, frame, n);
    ESP_LOGI(kTag, "Sent CRSF 0x2D PARAMETER_WRITE ELRS TX Wi-Fi trigger (%d B)", written);
    return written == static_cast<int>(n);
}

[[noreturn]] void enterElrsUsbPassthroughForever() {
    lockRxOutputsInFailsafe();
    initElrsUart1(420000u);

    // Flush any pending 115,200 WebSerial response before switching UART0 to 420,000 baud
    uart_wait_tx_done(UART_NUM_0, pdMS_TO_TICKS(100));
    uart_set_baudrate(UART_NUM_0, 420000u);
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
