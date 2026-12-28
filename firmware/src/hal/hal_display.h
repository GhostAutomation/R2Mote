#pragma once

#include <cstdint>

#include "r2mote_nvs.h"
#include "r2mote_osd.h"
#include "r2mote_types.h"

// Shared Zero-Idle-RAM Optional Display HAL Across R2Mote Lite & R2Mote RX (Issue #16)
// Authoritative References: ADR 0004, ADR 0005, ADR 0007
//
// Hardware Drivers:
//   - 0 = None:         0 B heap allocated, I2C (GPIO21/22) & VSPI (GPIO18/23/5/27/33/15) untouched!
//   - 1 = I2C 128x32:   SSD1306 @ 0x3C (400 kHz I2C_NUM_0, 512 B page buffer)
//   - 2 = I2C 128x64:   SSD1306 / SH1106 page-mode @ 0x3C (400 kHz I2C_NUM_0, 1,024 B page buffer)
//   - 3 = SPI 160x80:   ST7735S RGB565 IPS (VSPI @ 26.7 MHz + LEDC GPIO15, 7,680 B DMA band buffer)
//   - 4 = SPI 240x240:  ST7789 RGB565 IPS  (VSPI @ 40 MHz + LEDC GPIO15, 7,680 B DMA band buffer)

namespace r2mote::hal {

// Instantiates the selected display driver ONLY when cfg.disp_type != 0 (0 B heap when None).
bool initDisplayFromConfig(const R2MoteConfig& cfg, uint32_t now_ms);

// Non-blocking ~10 Hz (100 ms) diagnostic OSD render & disp_sleep_s burn-in dim/sleep poll on CPU1.
// Immediate no-op when cfg.disp_type == 0.
void pollDisplayCpu1(uint32_t now_ms,
                     const R2MoteConfig& cfg,
                     const OsdRenderInput& render_input);

// Applies live NVS updates (disp_bright, disp_rot, disp_sleep_s, or disp_type) without rebooting.
void notifyDisplayConfigUpdated(const R2MoteConfig& updated_cfg);

bool isDisplayHardwareActive();

}  // namespace r2mote::hal
