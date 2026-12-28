#include "hal/hal_display.h"

#include <algorithm>
#include <cstring>

#include "driver/gpio.h"
#include "driver/i2c.h"
#include "driver/ledc.h"
#include "driver/spi_master.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "hal/hal_ota_boot.h"
#include "pins_common.h"

namespace r2mote::hal {

namespace {

constexpr const char* kTag = "r2mote_disp";
constexpr uint32_t kOsdRefreshIntervalMs = 100u;  // ~10 Hz diagnostic OSD cadence on CPU1
constexpr i2c_port_t kOledI2cPort        = I2C_NUM_0;
constexpr uint8_t kOledI2cAddr           = 0x3Cu;
constexpr uint32_t kOledI2cHz            = 400000u;
constexpr uint16_t kTftBandRows          = 16u;

// Heap-allocated ONLY when cfg.disp_type != 0 (guarantees 0 B RAM overhead when None!)
struct DisplayRuntime {
    DisplayGeometry geom{};
    OsdBurnInController burn_in{};
    OsdPowerState applied_power = OsdPowerState::Active;
    uint8_t applied_brightness = 255u;
    uint32_t last_render_ms = 0u;
    bool rendered_once = false;

    // I2C OLED state
    bool i2c_installed = false;
    bool oled_present = false;
    uint8_t* oled_pages = nullptr;
    size_t oled_pages_bytes = 0u;

    // SPI TFT + LEDC state
    bool spi_installed = false;
    bool ledc_installed = false;
    spi_device_handle_t spi_dev = nullptr;
    uint16_t* tft_band_dma = nullptr;
    uint16_t tft_col_offset = 0u;
    uint16_t tft_row_offset = 0u;
};

SemaphoreHandle_t s_disp_mutex = nullptr;
StaticSemaphore_t s_disp_mutex_buf;
DisplayRuntime* s_rt = nullptr;  // Strictly nullptr when DisplayType::None!

void ensureDispMutex() {
    if (s_disp_mutex == nullptr) {
        s_disp_mutex = xSemaphoreCreateMutexStatic(&s_disp_mutex_buf);
    }
}

DisplayType sanitizeDisplayType(uint8_t raw) {
    if (raw <= static_cast<uint8_t>(DisplayType::SpiTft240x240)) {
        return static_cast<DisplayType>(raw);
    }
    return DisplayType::None;
}

// ---------------------------------------------------------------------------
// I2C SSD1306 / SH1106 OLED Helpers (GPIO21 SDA / GPIO22 SCL @ 400 kHz, 0x3C)
// ---------------------------------------------------------------------------

bool oledWriteCommands(const uint8_t* cmds, size_t count) {
    if (cmds == nullptr || count == 0u || count > 31u) {
        return false;
    }
    uint8_t pkt[32] = {};
    pkt[0] = 0x00u;  // Control byte: Co = 0, D/C# = 0 (command stream)
    std::memcpy(&pkt[1], cmds, count);
    return i2c_master_write_to_device(
               kOledI2cPort, kOledI2cAddr, pkt, count + 1u, pdMS_TO_TICKS(15)) == ESP_OK;
}

bool initOledHardware(DisplayRuntime* rt, uint8_t initial_contrast) {
    i2c_config_t conf = {};
    conf.mode = I2C_MODE_MASTER;
    conf.sda_io_num = PIN_I2C_SDA;
    conf.scl_io_num = PIN_I2C_SCL;
    conf.sda_pullup_en = GPIO_PULLUP_ENABLE;
    conf.scl_pullup_en = GPIO_PULLUP_ENABLE;
    conf.master.clk_speed = kOledI2cHz;

    if (i2c_param_config(kOledI2cPort, &conf) != ESP_OK ||
        i2c_driver_install(kOledI2cPort, conf.mode, 0, 0, 0) != ESP_OK) {
        ESP_LOGE(kTag, "Failed initializing I2C0 for OLED on SDA=%d SCL=%d", PIN_I2C_SDA, PIN_I2C_SCL);
        return false;
    }
    rt->i2c_installed = true;

    const bool is_64 = (rt->geom.phys_height == 64u);
    const uint8_t init_seq[] = {
        0xAEu,                                // Display OFF
        0xD5u, 0x80u,                         // Oscillator divider
        0xA8u, static_cast<uint8_t>(is_64 ? 0x3Fu : 0x1Fu),  // Multiplex ratio (63 or 31)
        0xD3u, 0x00u,                         // Display offset 0
        0x40u,                                // Start line 0
        0x8Du, 0x14u,                         // Enable internal charge pump
        0x20u, 0x02u,                         // Page Addressing Mode (SSD1306 & SH1106 compatible!)
        0xA1u,                                // Segment remap
        0xC8u,                                // COM output scan direction remapped
        0xDAu, static_cast<uint8_t>(is_64 ? 0x12u : 0x02u),  // COM pins hardware config
        0x81u, initial_contrast,              // Contrast control
        0xD9u, 0xF1u,                         // Pre-charge period
        0xDBu, 0x40u,                         // VCOMH deselect level
        0xA4u,                                // Entire display ON from RAM
        0xA6u,                                // Normal (non-inverted) display
        0xAFu,                                // Display ON
    };

    if (!oledWriteCommands(init_seq, sizeof(init_seq))) {
        ESP_LOGW(kTag, "No I2C OLED acknowledged 0x%02X; continuing non-blocking", kOledI2cAddr);
        rt->oled_present = false;
        return false;
    }

    rt->oled_present = true;
    ESP_LOGI(kTag,
             "Initialized I2C OLED %ux%u @ 0x%02X (400 kHz, %u B page buffer)",
             static_cast<unsigned>(rt->geom.phys_width),
             static_cast<unsigned>(rt->geom.phys_height),
             kOledI2cAddr,
             static_cast<unsigned>(rt->oled_pages_bytes));
    return true;
}

void applyOledPowerAndContrast(DisplayRuntime* rt, OsdPowerState state, uint8_t contrast) {
    if (!rt->oled_present) {
        return;
    }
    if (state == OsdPowerState::Sleeping) {
        const uint8_t sleep_cmd[] = {0xAEu};  // Hardware sleep (0xAE)
        (void)oledWriteCommands(sleep_cmd, sizeof(sleep_cmd));
    } else {
        const uint8_t wake_cmds[] = {0x81u, contrast, 0xAFu};
        (void)oledWriteCommands(wake_cmds, sizeof(wake_cmds));
    }
}

void flushOledPageBuffer(DisplayRuntime* rt) {
    if (!rt->oled_present || rt->oled_pages == nullptr) {
        return;
    }
    const uint8_t num_pages = static_cast<uint8_t>(rt->geom.phys_height / 8u);
    uint8_t data_pkt[1u + 128u] = {};
    data_pkt[0] = 0x40u;  // Control byte: Co = 0, D/C# = 1 (GDDRAM data stream)

    for (uint8_t p = 0u; p < num_pages; ++p) {
        const uint8_t addr_cmds[] = {
            static_cast<uint8_t>(0xB0u | (p & 0x07u)),  // Page start address
            0x00u,                                       // Lower column start = 0
            0x10u,                                       // Higher column start = 0
        };
        if (!oledWriteCommands(addr_cmds, sizeof(addr_cmds))) {
            return;
        }
        std::memcpy(&data_pkt[1], &rt->oled_pages[static_cast<size_t>(p) * 128u], 128u);
        if (i2c_master_write_to_device(
                kOledI2cPort, kOledI2cAddr, data_pkt, sizeof(data_pkt), pdMS_TO_TICKS(15)) != ESP_OK) {
            return;
        }
    }
}

// ---------------------------------------------------------------------------
// VSPI ST7735S (160x80) & ST7789 (240x240) TFT + GPIO15 LEDC Backlight Helpers
// ---------------------------------------------------------------------------

void IRAM_ATTR spiPreTransferDcCallback(spi_transaction_t* t) {
    const int dc_level = static_cast<int>(reinterpret_cast< intptr_t >(t->user));
    gpio_set_level(static_cast<gpio_num_t>(PIN_DISP_DC), dc_level);
}

void tftSendCmd(spi_device_handle_t spi, uint8_t cmd) {
    spi_transaction_t t = {};
    t.length = 8u;
    t.tx_buffer = &cmd;
    t.user = reinterpret_cast<void*>(static_cast<intptr_t>(0));
    (void)spi_device_polling_transmit(spi, &t);
}

void tftSendData(spi_device_handle_t spi, const void* data, size_t len_bytes) {
    if (data == nullptr || len_bytes == 0u) {
        return;
    }
    spi_transaction_t t = {};
    t.length = len_bytes * 8u;
    t.tx_buffer = data;
    t.user = reinterpret_cast<void*>(static_cast<intptr_t>(1));
    (void)spi_device_polling_transmit(spi, &t);
}

void setTftBacklightDuty(DisplayRuntime* rt, uint8_t duty) {
    if (!rt->ledc_installed) {
        return;
    }
    (void)ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, duty);
    (void)ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

bool initSpiTftHardware(DisplayRuntime* rt, uint8_t initial_bright) {
    // 1. Configure DC (GPIO27) and RES (GPIO33) outputs
    gpio_config_t io_cfg = {};
    io_cfg.pin_bit_mask = (1ULL << PIN_DISP_DC) | (1ULL << PIN_DISP_RES);
    io_cfg.mode = GPIO_MODE_OUTPUT;
    io_cfg.pull_up_en = GPIO_PULLUP_DISABLE;
    io_cfg.pull_down_en = GPIO_PULLDOWN_DISABLE;
    io_cfg.intr_type = GPIO_INTR_DISABLE;
    if (gpio_config(&io_cfg) != ESP_OK) {
        return false;
    }
    gpio_set_level(static_cast<gpio_num_t>(PIN_DISP_DC), 0);
    gpio_set_level(static_cast<gpio_num_t>(PIN_DISP_RES), 1);

    // 2. Configure GPIO15 (PIN_DISP_BLK) LEDC PWM backlight
    ledc_timer_config_t tmr = {};
    tmr.speed_mode = LEDC_LOW_SPEED_MODE;
    tmr.duty_resolution = LEDC_TIMER_8_BIT;
    tmr.timer_num = LEDC_TIMER_0;
    tmr.freq_hz = 5000u;
    tmr.clk_cfg = LEDC_AUTO_CLK;
    if (ledc_timer_config(&tmr) == ESP_OK) {
        ledc_channel_config_t ch = {};
        ch.gpio_num = PIN_DISP_BLK;
        ch.speed_mode = LEDC_LOW_SPEED_MODE;
        ch.channel = LEDC_CHANNEL_0;
        ch.intr_type = LEDC_INTR_DISABLE;
        ch.timer_sel = LEDC_TIMER_0;
        ch.duty = 0u;
        ch.hpoint = 0;
        if (ledc_channel_config(&ch) == ESP_OK) {
            rt->ledc_installed = true;
        }
    }

    // 3. Configure native VSPI (SPI3_HOST: SCK=18, MOSI=23, CS=5)
    spi_bus_config_t buscfg = {};
    buscfg.mosi_io_num = PIN_SPI_MOSI;
    buscfg.miso_io_num = -1;
    buscfg.sclk_io_num = PIN_SPI_SCK;
    buscfg.quadwp_io_num = -1;
    buscfg.quadhd_io_num = -1;
    buscfg.max_transfer_sz = static_cast<int>(240u * kTftBandRows * sizeof(uint16_t) + 16u);

    if (spi_bus_initialize(SPI3_HOST, &buscfg, SPI_DMA_CH_AUTO) != ESP_OK) {
        ESP_LOGE(kTag, "spi_bus_initialize(VSPI) failed");
        return false;
    }
    rt->spi_installed = true;

    const bool is_st7789 = (rt->geom.type == DisplayType::SpiTft240x240);
    spi_device_interface_config_t devcfg = {};
    devcfg.clock_speed_hz = is_st7789 ? 40000000 : 26666667;
    devcfg.mode = 0;
    devcfg.spics_io_num = PIN_DISP_CS;
    devcfg.queue_size = 2;
    devcfg.pre_cb = &spiPreTransferDcCallback;

    if (spi_bus_add_device(SPI3_HOST, &devcfg, &rt->spi_dev) != ESP_OK) {
        ESP_LOGE(kTag, "spi_bus_add_device(DISP_CS=GPIO%d) failed", PIN_DISP_CS);
        return false;
    }

    // 4. Hardware reset & panel initialization sequence
    gpio_set_level(static_cast<gpio_num_t>(PIN_DISP_RES), 0);
    vTaskDelay(pdMS_TO_TICKS(15));
    gpio_set_level(static_cast<gpio_num_t>(PIN_DISP_RES), 1);
    vTaskDelay(pdMS_TO_TICKS(20));

    tftSendCmd(rt->spi_dev, 0x01u);  // SWRESET
    vTaskDelay(pdMS_TO_TICKS(50));
    tftSendCmd(rt->spi_dev, 0x11u);  // SLPOUT
    vTaskDelay(pdMS_TO_TICKS(50));

    const uint8_t colmod_16bpp = 0x55u;  // 16-bit RGB565
    tftSendCmd(rt->spi_dev, 0x3Au);
    tftSendData(rt->spi_dev, &colmod_16bpp, 1u);

    if (is_st7789) {
        // ST7789 240x240 IPS: MADCTL = 0x00 (RGB), offsets (0, 0)
        const uint8_t madctl = 0x00u;
        tftSendCmd(rt->spi_dev, 0x36u);
        tftSendData(rt->spi_dev, &madctl, 1u);
        rt->tft_col_offset = 0u;
        rt->tft_row_offset = 0u;
    } else {
        // ST7735S 0.96" 160x80 IPS landscape: MADCTL = 0x68 (MX|MV|BGR), offsets (1, 26)
        const uint8_t madctl = 0x68u;
        tftSendCmd(rt->spi_dev, 0x36u);
        tftSendData(rt->spi_dev, &madctl, 1u);
        rt->tft_col_offset = 1u;
        rt->tft_row_offset = 26u;
    }

    tftSendCmd(rt->spi_dev, 0x21u);  // INVON (IPS panels)
    tftSendCmd(rt->spi_dev, 0x13u);  // NORON
    vTaskDelay(pdMS_TO_TICKS(10));
    tftSendCmd(rt->spi_dev, 0x29u);  // DISPON

    setTftBacklightDuty(rt, initial_bright);
    ESP_LOGI(kTag,
             "Initialized SPI TFT %s (%ux%u @ %d MHz, LEDC BLK=GPIO%d)",
             is_st7789 ? "ST7789" : "ST7735S",
             static_cast<unsigned>(rt->geom.phys_width),
             static_cast<unsigned>(rt->geom.phys_height),
             devcfg.clock_speed_hz / 1000000,
             PIN_DISP_BLK);
    return true;
}

void applyTftPowerAndBacklight(DisplayRuntime* rt, OsdPowerState state, uint8_t bright) {
    if (rt->spi_dev == nullptr) {
        return;
    }
    if (state == OsdPowerState::Sleeping) {
        setTftBacklightDuty(rt, 0u);
        tftSendCmd(rt->spi_dev, 0x28u);  // DISPOFF
    } else {
        if (rt->applied_power == OsdPowerState::Sleeping) {
            tftSendCmd(rt->spi_dev, 0x29u);  // DISPON
        }
        setTftBacklightDuty(rt, bright);
    }
}

void flushTftSceneBands(DisplayRuntime* rt, const OsdScene& scene) {
    if (rt->spi_dev == nullptr || rt->tft_band_dma == nullptr) {
        return;
    }

    const uint16_t x0 = rt->tft_col_offset;
    const uint16_t x1 = static_cast<uint16_t>(rt->tft_col_offset + rt->geom.phys_width - 1u);
    const uint8_t caset[4] = {
        static_cast<uint8_t>((x0 >> 8u) & 0xFFu),
        static_cast<uint8_t>(x0 & 0xFFu),
        static_cast<uint8_t>((x1 >> 8u) & 0xFFu),
        static_cast<uint8_t>(x1 & 0xFFu),
    };
    tftSendCmd(rt->spi_dev, 0x2Au);  // CASET
    tftSendData(rt->spi_dev, caset, sizeof(caset));

    for (uint16_t py = 0u; py < rt->geom.phys_height; py = static_cast<uint16_t>(py + kTftBandRows)) {
        const uint16_t bh = std::min<uint16_t>(
            kTftBandRows, static_cast<uint16_t>(rt->geom.phys_height - py));

        rasterizeSceneToRgb565Band(scene, py, bh, rt->tft_band_dma, /*big_endian=*/true);

        const uint16_t y0 = static_cast<uint16_t>(rt->tft_row_offset + py);
        const uint16_t y1 = static_cast<uint16_t>(y0 + bh - 1u);
        const uint8_t raset[4] = {
            static_cast<uint8_t>((y0 >> 8u) & 0xFFu),
            static_cast<uint8_t>(y0 & 0xFFu),
            static_cast<uint8_t>((y1 >> 8u) & 0xFFu),
            static_cast<uint8_t>(y1 & 0xFFu),
        };
        tftSendCmd(rt->spi_dev, 0x2Bu);  // RASET
        tftSendData(rt->spi_dev, raset, sizeof(raset));
        tftSendCmd(rt->spi_dev, 0x2Cu);  // RAMWR
        tftSendData(rt->spi_dev,
                    rt->tft_band_dma,
                    static_cast<size_t>(rt->geom.phys_width) * bh * sizeof(uint16_t));
    }
}

void teardownDisplayLocked() {
    if (s_rt == nullptr) {
        return;
    }
    if (s_rt->ledc_installed) {
        setTftBacklightDuty(s_rt, 0u);
    }
    if (s_rt->spi_dev != nullptr) {
        (void)spi_bus_remove_device(s_rt->spi_dev);
        s_rt->spi_dev = nullptr;
    }
    if (s_rt->spi_installed) {
        (void)spi_bus_free(SPI3_HOST);
        s_rt->spi_installed = false;
    }
    if (s_rt->i2c_installed) {
        (void)i2c_driver_delete(kOledI2cPort);
        s_rt->i2c_installed = false;
    }
    if (s_rt->oled_pages != nullptr) {
        heap_caps_free(s_rt->oled_pages);
        s_rt->oled_pages = nullptr;
    }
    if (s_rt->tft_band_dma != nullptr) {
        heap_caps_free(s_rt->tft_band_dma);
        s_rt->tft_band_dma = nullptr;
    }
    delete s_rt;
    s_rt = nullptr;
}

bool instantiateDisplayLocked(const R2MoteConfig& cfg, uint32_t now_ms) {
    teardownDisplayLocked();

    const DisplayType dtype = sanitizeDisplayType(cfg.disp_type);
    if (dtype == DisplayType::None) {
        // Strict 0 B heap/RAM allocation and untouched display pins when disp_type == 0!
        return true;
    }

    auto* rt = new DisplayRuntime{};
    rt->geom = getDisplayGeometry(dtype, cfg.disp_rot);
    rt->burn_in.reset(now_ms);
    rt->applied_power = OsdPowerState::Active;
    rt->applied_brightness = cfg.disp_bright;

    if (rt->geom.is_oled) {
        rt->oled_pages_bytes =
            static_cast<size_t>(rt->geom.phys_width) * (rt->geom.phys_height / 8u);
        rt->oled_pages = static_cast<uint8_t*>(
            heap_caps_malloc(rt->oled_pages_bytes, MALLOC_CAP_8BIT));
        if (rt->oled_pages == nullptr) {
            delete rt;
            return false;
        }
        std::memset(rt->oled_pages, 0, rt->oled_pages_bytes);
        (void)initOledHardware(rt, cfg.disp_bright);
    } else if (rt->geom.is_color_tft) {
        const size_t band_bytes =
            static_cast<size_t>(rt->geom.phys_width) * kTftBandRows * sizeof(uint16_t);
        rt->tft_band_dma = static_cast<uint16_t*>(
            heap_caps_malloc(band_bytes, MALLOC_CAP_DMA));
        if (rt->tft_band_dma == nullptr) {
            delete rt;
            return false;
        }
        if (!initSpiTftHardware(rt, cfg.disp_bright)) {
            s_rt = rt;
            teardownDisplayLocked();
            return false;
        }
    }

    s_rt = rt;
    return true;
}

}  // namespace

bool initDisplayFromConfig(const R2MoteConfig& cfg, uint32_t now_ms) {
    if (sanitizeDisplayType(cfg.disp_type) == DisplayType::None) {
        return true;  // Fast path: 0 B allocated, no mutex/driver touched
    }
    ensureDispMutex();
    xSemaphoreTake(s_disp_mutex, portMAX_DELAY);
    const bool ok = instantiateDisplayLocked(cfg, now_ms);
    xSemaphoreGive(s_disp_mutex);
    return ok;
}

void pollDisplayCpu1(uint32_t now_ms,
                     const R2MoteConfig& cfg,
                     const OsdRenderInput& render_input) {
    if (s_rt == nullptr) {
        return;  // Zero overhead when DisplayType::None
    }

    ensureDispMutex();
    xSemaphoreTake(s_disp_mutex, portMAX_DELAY);
    if (s_rt == nullptr) {
        xSemaphoreGive(s_disp_mutex);
        return;
    }

    // Keep rotation synchronized if updated live
    if (s_rt->geom.rotation != static_cast<uint8_t>(cfg.disp_rot & 0x03u)) {
        s_rt->geom = getDisplayGeometry(s_rt->geom.type, cfg.disp_rot);
    }

    bool woke_up = false;
    const OsdPowerState pwr = s_rt->burn_in.update(now_ms, cfg, render_input, &woke_up);
    const uint8_t target_bright = s_rt->burn_in.effectiveBrightness(cfg);

    if (pwr != s_rt->applied_power || target_bright != s_rt->applied_brightness) {
        if (s_rt->geom.is_oled) {
            applyOledPowerAndContrast(s_rt, pwr, target_bright);
        } else if (s_rt->geom.is_color_tft) {
            applyTftPowerAndBacklight(s_rt, pwr, target_bright);
        }
        s_rt->applied_power = pwr;
        s_rt->applied_brightness = target_bright;
    }

    if (pwr == OsdPowerState::Sleeping) {
        xSemaphoreGive(s_disp_mutex);
        return;
    }

    const bool due =
        !s_rt->rendered_once ||
        woke_up ||
        (static_cast<uint32_t>(now_ms - s_rt->last_render_ms) >= kOsdRefreshIntervalMs);

    if (due) {
        OsdScene scene{};
        buildDiagnosticOsdScene(s_rt->geom, render_input, &scene);
        if (s_rt->geom.is_oled) {
            if (rasterizeSceneToOledPageBuffer(scene, s_rt->oled_pages, s_rt->oled_pages_bytes) > 0u) {
                flushOledPageBuffer(s_rt);
            }
        } else if (s_rt->geom.is_color_tft) {
            flushTftSceneBands(s_rt, scene);
        }
        s_rt->rendered_once = true;
        s_rt->last_render_ms = now_ms;
    }

    xSemaphoreGive(s_disp_mutex);
}

void notifyDisplayConfigUpdated(const R2MoteConfig& updated_cfg) {
    const DisplayType desired = sanitizeDisplayType(updated_cfg.disp_type);
    if (s_rt == nullptr && desired == DisplayType::None) {
        return;
    }

    ensureDispMutex();
    xSemaphoreTake(s_disp_mutex, portMAX_DELAY);
    const uint32_t now_ms = millis32();
    if (s_rt == nullptr || s_rt->geom.type != desired) {
        (void)instantiateDisplayLocked(updated_cfg, now_ms);
    } else {
        s_rt->geom = getDisplayGeometry(desired, updated_cfg.disp_rot);
        s_rt->burn_in.forceWake(now_ms);
        s_rt->rendered_once = false;  // Trigger immediate redraw at new rotation/brightness
    }
    xSemaphoreGive(s_disp_mutex);
}

bool isDisplayHardwareActive() {
    return s_rt != nullptr;
}

}  // namespace r2mote::hal
