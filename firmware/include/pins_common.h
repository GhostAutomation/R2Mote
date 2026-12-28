#pragma once

// Unified Stage 1 & Stage 2 GPIO Allocation for R2Mote Lite & R2Mote RX
// Authoritative Reference: ADR 0007 & GitHub Issue #13
// Target MCU: Classic ESP32-WROOM-32E / WROOM-32 (No PSRAM; WROVER strictly banned)

#if defined(R2MOTE_ROLE_LITE) && defined(R2MOTE_ROLE_RX)
#error "Cannot define both R2MOTE_ROLE_LITE and R2MOTE_ROLE_RX simultaneously."
#endif

#if !defined(R2MOTE_ROLE_LITE) && !defined(R2MOTE_ROLE_RX) && !defined(R2MOTE_NATIVE_TEST)
#error "Must define either R2MOTE_ROLE_LITE or R2MOTE_ROLE_RX."
#endif

namespace r2mote::pin_checks {

// Forbidden ESP32 silicon-trap pins (ADR 0007):
//   GPIO0        : Boot mode strapping trap
//   GPIO6..11    : Connected to internal SPI Flash
//   GPIO12 (MTDI): Forces 1.8V VDD_SDIO flash brownout if pulled high at reset
constexpr bool isSiliconTrapPin(int gpio) {
    return (gpio == 0) || (gpio >= 6 && gpio <= 11) || (gpio == 12);
}

// Unbonded / non-existent GPIOs on Classic ESP32-WROOM-32E
constexpr bool isUnbondedEsp32Pin(int gpio) {
    return (gpio < 0) || (gpio > 39) || (gpio == 20) || (gpio == 24) ||
           (gpio >= 28 && gpio <= 31);
}

constexpr bool isValidR2MotePin(int gpio) {
    return !isUnbondedEsp32Pin(gpio) && !isSiliconTrapPin(gpio);
}

// Input-only GPIOs on Classic ESP32 (lack output drivers and internal pull-ups)
constexpr bool isInputOnlyEsp32Pin(int gpio) {
    return (gpio >= 34 && gpio <= 39);
}

constexpr bool isValidOutputPin(int gpio) {
    return isValidR2MotePin(gpio) && !isInputOnlyEsp32Pin(gpio);
}

template <typename... Pins>
constexpr bool areAllUnique(Pins... pins) {
    const int arr[] = {pins...};
    const int n = static_cast<int>(sizeof...(pins));
    for (int i = 0; i < n; ++i) {
        for (int j = i + 1; j < n; ++j) {
            if (arr[i] == arr[j]) {
                return false;
            }
        }
    }
    return true;
}

}  // namespace r2mote::pin_checks

// ---------------------------------------------------------------------------
// Shared GPIOs across R2Mote Lite and R2Mote RX (ADR 0007)
// ---------------------------------------------------------------------------
constexpr int PIN_USB_TXD0      = 1;   // UART0 TX (DevKit USB-UART: esptool-js, WebSerial, ELRS passthrough)
constexpr int PIN_USB_RXD0      = 3;   // UART0 RX (DevKit USB-UART)
constexpr int PIN_LED_STATUS    = 2;   // Active-high 0805 status LED via 2.2k to GND
constexpr int PIN_ELRS_RX       = 16;  // UART1 RX <- ELRS TX (420,000 baud CRSF; WROVER banned!)
constexpr int PIN_ELRS_TX       = 17;  // UART1 TX -> ELRS RX (420,000 baud CRSF + JP_ELRS_BOOT on Lite)
constexpr int PIN_I2C_SDA       = 21;  // 4-pin I2C OLED SDA (4.7k pull-up to 3V3_CARRIER)
constexpr int PIN_I2C_SCL       = 22;  // 4-pin I2C OLED SCL (4.7k pull-up to 3V3_CARRIER)
constexpr int PIN_SPI_SCK       = 18;  // Native VSPI SCK (8-pin TFT & Tier 2 MAX3421E)
constexpr int PIN_SPI_MISO      = 19;  // Native VSPI MISO (Tier 2 MAX3421E)
constexpr int PIN_SPI_MOSI      = 23;  // Native VSPI MOSI (8-pin TFT & Tier 2 MAX3421E)
constexpr int PIN_DISP_CS       = 5;   // 8-pin SPI TFT CS (10k pull-up to 3V3_CARRIER)
constexpr int PIN_DISP_DC       = 27;  // 8-pin SPI TFT Data/Command
constexpr int PIN_DISP_RES      = 33;  // 8-pin SPI TFT Reset
constexpr int PIN_DISP_BLK      = 15;  // 8-pin SPI TFT Backlight (LEDC PWM; no pull-down for MTDO)
constexpr int PIN_BTN_BIND_WIFI = 35;  // Input-only tactile switch to GND (external 10k pull-up + 100nF)
constexpr int PIN_ADC_PWR       = 34;  // Input-only ADC1_CH6 (Lite: 2:1 1S VBAT; RX: 11:1 VIN_DROID)

// Compile-time silicon-trap and direction verification for Shared GPIOs
static_assert(r2mote::pin_checks::isValidOutputPin(PIN_USB_TXD0), "PIN_USB_TXD0 violates ESP32 pin rules");
static_assert(r2mote::pin_checks::isValidR2MotePin(PIN_USB_RXD0), "PIN_USB_RXD0 violates ESP32 pin rules");
static_assert(r2mote::pin_checks::isValidOutputPin(PIN_LED_STATUS), "PIN_LED_STATUS violates ESP32 pin rules");
static_assert(r2mote::pin_checks::isValidR2MotePin(PIN_ELRS_RX), "PIN_ELRS_RX violates ESP32 pin rules");
static_assert(r2mote::pin_checks::isValidOutputPin(PIN_ELRS_TX), "PIN_ELRS_TX violates ESP32 pin rules");
static_assert(r2mote::pin_checks::isValidOutputPin(PIN_I2C_SDA), "PIN_I2C_SDA violates ESP32 pin rules");
static_assert(r2mote::pin_checks::isValidOutputPin(PIN_I2C_SCL), "PIN_I2C_SCL violates ESP32 pin rules");
static_assert(r2mote::pin_checks::isValidOutputPin(PIN_SPI_SCK), "PIN_SPI_SCK violates ESP32 pin rules");
static_assert(r2mote::pin_checks::isValidR2MotePin(PIN_SPI_MISO), "PIN_SPI_MISO violates ESP32 pin rules");
static_assert(r2mote::pin_checks::isValidOutputPin(PIN_SPI_MOSI), "PIN_SPI_MOSI violates ESP32 pin rules");
static_assert(r2mote::pin_checks::isValidOutputPin(PIN_DISP_CS), "PIN_DISP_CS violates ESP32 pin rules");
static_assert(r2mote::pin_checks::isValidOutputPin(PIN_DISP_DC), "PIN_DISP_DC violates ESP32 pin rules");
static_assert(r2mote::pin_checks::isValidOutputPin(PIN_DISP_RES), "PIN_DISP_RES violates ESP32 pin rules");
static_assert(r2mote::pin_checks::isValidOutputPin(PIN_DISP_BLK), "PIN_DISP_BLK violates ESP32 pin rules");
static_assert(r2mote::pin_checks::isValidR2MotePin(PIN_BTN_BIND_WIFI), "PIN_BTN_BIND_WIFI violates ESP32 pin rules");
static_assert(r2mote::pin_checks::isValidR2MotePin(PIN_ADC_PWR), "PIN_ADC_PWR violates ESP32 pin rules");

// Explicit silicon-trap negative assertions (0, 6..11, 12)
static_assert(r2mote::pin_checks::isSiliconTrapPin(0), "GPIO0 must be flagged as silicon trap");
static_assert(r2mote::pin_checks::isSiliconTrapPin(6), "GPIO6 must be flagged as silicon trap");
static_assert(r2mote::pin_checks::isSiliconTrapPin(7), "GPIO7 must be flagged as silicon trap");
static_assert(r2mote::pin_checks::isSiliconTrapPin(8), "GPIO8 must be flagged as silicon trap");
static_assert(r2mote::pin_checks::isSiliconTrapPin(9), "GPIO9 must be flagged as silicon trap");
static_assert(r2mote::pin_checks::isSiliconTrapPin(10), "GPIO10 must be flagged as silicon trap");
static_assert(r2mote::pin_checks::isSiliconTrapPin(11), "GPIO11 must be flagged as silicon trap");
static_assert(r2mote::pin_checks::isSiliconTrapPin(12), "GPIO12 must be flagged as silicon trap");

// ---------------------------------------------------------------------------
// R2Mote Lite Role-Specific GPIOs (ADR 0002 & ADR 0007)
// ---------------------------------------------------------------------------
#ifdef R2MOTE_ROLE_LITE
constexpr int PIN_BTN_PAIR = 36;  // Input-only (VP): external 10k pull-up + 100nF (3s hold = Convention Lock pair)
constexpr int PIN_MAX_CS   = 4;   // Tier 2 HW-244 MAX3421E SPI CS (external 10k pull-up)
constexpr int PIN_MAX_RST  = 32;  // Tier 2 HW-244 MAX3421E Reset
constexpr int PIN_MAX_INT  = 39;  // Input-only (VN): Tier 2 HW-244 MAX3421E IRQ (external 10k pull-up)

static_assert(r2mote::pin_checks::isValidR2MotePin(PIN_BTN_PAIR), "PIN_BTN_PAIR violates ESP32 pin rules");
static_assert(r2mote::pin_checks::isValidOutputPin(PIN_MAX_CS), "PIN_MAX_CS violates ESP32 pin rules");
static_assert(r2mote::pin_checks::isValidOutputPin(PIN_MAX_RST), "PIN_MAX_RST violates ESP32 pin rules");
static_assert(r2mote::pin_checks::isValidR2MotePin(PIN_MAX_INT), "PIN_MAX_INT violates ESP32 pin rules");

static_assert(
    r2mote::pin_checks::areAllUnique(
        PIN_USB_TXD0, PIN_USB_RXD0, PIN_LED_STATUS, PIN_ELRS_RX, PIN_ELRS_TX,
        PIN_I2C_SDA, PIN_I2C_SCL, PIN_SPI_SCK, PIN_SPI_MISO, PIN_SPI_MOSI,
        PIN_DISP_CS, PIN_DISP_DC, PIN_DISP_RES, PIN_DISP_BLK,
        PIN_BTN_BIND_WIFI, PIN_ADC_PWR,
        PIN_BTN_PAIR, PIN_MAX_CS, PIN_MAX_RST, PIN_MAX_INT),
    "Duplicate GPIO assignment detected in R2Mote Lite pin map");
#endif  // R2MOTE_ROLE_LITE

// ---------------------------------------------------------------------------
// R2Mote RX Role-Specific GPIOs (ADR 0004 & ADR 0007)
// ---------------------------------------------------------------------------
#ifdef R2MOTE_ROLE_RX
constexpr int PIN_CAN_TX   = 4;   // TWAI TX -> SN65HVD230DR D (external 10k pull-up holds bus recessive)
constexpr int PIN_CAN_RX   = 36;  // Input-only (VP): TWAI RX <- SN65HVD230DR R (external 10k pull-up)
constexpr int PIN_DROID_TX = 32;  // UART2 TX (220R series; supports native UART_SIGNAL_TXD_INV for SBUS)
constexpr int PIN_DROID_RX = 39;  // Input-only (VN): UART2 RX via reverse-blocking Schottky + 10k to 3V3
constexpr int PIN_PWM_CH1  = 25;  // Tier 2 50Hz PWM CH1 (external 10k pull-down + 220R series)
constexpr int PIN_PWM_CH2  = 26;  // Tier 2 50Hz PWM CH2 (external 10k pull-down + 220R series)
constexpr int PIN_PWM_CH3  = 13;  // Tier 2 50Hz PWM CH3 (external 10k pull-down + 220R series)
constexpr int PIN_PWM_CH4  = 14;  // Tier 2 50Hz PWM CH4 (external 10k pull-down + 220R series)

static_assert(r2mote::pin_checks::isValidOutputPin(PIN_CAN_TX), "PIN_CAN_TX violates ESP32 pin rules");
static_assert(r2mote::pin_checks::isValidR2MotePin(PIN_CAN_RX), "PIN_CAN_RX violates ESP32 pin rules");
static_assert(r2mote::pin_checks::isValidOutputPin(PIN_DROID_TX), "PIN_DROID_TX violates ESP32 pin rules");
static_assert(r2mote::pin_checks::isValidR2MotePin(PIN_DROID_RX), "PIN_DROID_RX violates ESP32 pin rules");
static_assert(r2mote::pin_checks::isValidOutputPin(PIN_PWM_CH1), "PIN_PWM_CH1 violates ESP32 pin rules");
static_assert(r2mote::pin_checks::isValidOutputPin(PIN_PWM_CH2), "PIN_PWM_CH2 violates ESP32 pin rules");
static_assert(r2mote::pin_checks::isValidOutputPin(PIN_PWM_CH3), "PIN_PWM_CH3 violates ESP32 pin rules");
static_assert(r2mote::pin_checks::isValidOutputPin(PIN_PWM_CH4), "PIN_PWM_CH4 violates ESP32 pin rules");

static_assert(
    r2mote::pin_checks::areAllUnique(
        PIN_USB_TXD0, PIN_USB_RXD0, PIN_LED_STATUS, PIN_ELRS_RX, PIN_ELRS_TX,
        PIN_I2C_SDA, PIN_I2C_SCL, PIN_SPI_SCK, PIN_SPI_MISO, PIN_SPI_MOSI,
        PIN_DISP_CS, PIN_DISP_DC, PIN_DISP_RES, PIN_DISP_BLK,
        PIN_BTN_BIND_WIFI, PIN_ADC_PWR,
        PIN_CAN_TX, PIN_CAN_RX, PIN_DROID_TX, PIN_DROID_RX,
        PIN_PWM_CH1, PIN_PWM_CH2, PIN_PWM_CH3, PIN_PWM_CH4),
    "Duplicate GPIO assignment detected in R2Mote RX pin map");
#endif  // R2MOTE_ROLE_RX
