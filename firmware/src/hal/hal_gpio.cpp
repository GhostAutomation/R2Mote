#include "hal/hal_gpio.h"

#include "driver/gpio.h"
#include "pins_common.h"

namespace r2mote::hal {

void lockRxOutputsInFailsafe() {
#ifdef R2MOTE_ROLE_RX
    // 1. Pre-load CAN_TX (GPIO4) HIGH (recessive on SN65HVD230DR) BEFORE enabling output driver
    //    so reset/Maintenance Mode never pulls the droid CAN bus dominant.
    gpio_set_level(static_cast<gpio_num_t>(PIN_CAN_TX), 1);
    gpio_config_t can_tx_cfg = {};
    can_tx_cfg.pin_bit_mask = (1ULL << PIN_CAN_TX);
    can_tx_cfg.mode = GPIO_MODE_OUTPUT;
    can_tx_cfg.pull_up_en = GPIO_PULLUP_ENABLE;
    can_tx_cfg.pull_down_en = GPIO_PULLDOWN_DISABLE;
    can_tx_cfg.intr_type = GPIO_INTR_DISABLE;
    gpio_config(&can_tx_cfg);
    gpio_set_level(static_cast<gpio_num_t>(PIN_CAN_TX), 1);

    // 2. Pre-load PWM_CH1..CH4 (GPIO25, 26, 13, 14) LOW (No Pulses) + pull-down
    const int pwm_pins[4] = {PIN_PWM_CH1, PIN_PWM_CH2, PIN_PWM_CH3, PIN_PWM_CH4};
    uint64_t pwm_mask = 0;
    for (int p : pwm_pins) {
        gpio_set_level(static_cast<gpio_num_t>(p), 0);
        pwm_mask |= (1ULL << p);
    }
    gpio_config_t pwm_cfg = {};
    pwm_cfg.pin_bit_mask = pwm_mask;
    pwm_cfg.mode = GPIO_MODE_OUTPUT;
    pwm_cfg.pull_up_en = GPIO_PULLUP_DISABLE;
    pwm_cfg.pull_down_en = GPIO_PULLDOWN_ENABLE;
    pwm_cfg.intr_type = GPIO_INTR_DISABLE;
    gpio_config(&pwm_cfg);
    for (int p : pwm_pins) {
        gpio_set_level(static_cast<gpio_num_t>(p), 0);
    }

    // 3. Keep DROID_TX (GPIO32) idle high-impedance with pull-up when serial_mode == 0 / Maintenance
    gpio_config_t droid_tx_cfg = {};
    droid_tx_cfg.pin_bit_mask = (1ULL << PIN_DROID_TX);
    droid_tx_cfg.mode = GPIO_MODE_INPUT;
    droid_tx_cfg.pull_up_en = GPIO_PULLUP_ENABLE;
    droid_tx_cfg.pull_down_en = GPIO_PULLDOWN_DISABLE;
    droid_tx_cfg.intr_type = GPIO_INTR_DISABLE;
    gpio_config(&droid_tx_cfg);
#endif
}

bool initUiGpios() {
    // Active-high status LED on GPIO2
    gpio_set_level(static_cast<gpio_num_t>(PIN_LED_STATUS), 1);
    gpio_config_t led_cfg = {};
    led_cfg.pin_bit_mask = (1ULL << PIN_LED_STATUS);
    led_cfg.mode = GPIO_MODE_OUTPUT;
    led_cfg.pull_up_en = GPIO_PULLUP_DISABLE;
    led_cfg.pull_down_en = GPIO_PULLDOWN_DISABLE;
    led_cfg.intr_type = GPIO_INTR_DISABLE;
    if (gpio_config(&led_cfg) != ESP_OK) {
        return false;
    }

    // Input-only tactile switch(es) with external 10k pull-up + 100nF RC debounce on Carrier PCB
    uint64_t btn_mask = (1ULL << PIN_BTN_BIND_WIFI);
#ifdef R2MOTE_ROLE_LITE
    btn_mask |= (1ULL << PIN_BTN_PAIR);
#endif
    gpio_config_t btn_cfg = {};
    btn_cfg.pin_bit_mask = btn_mask;
    btn_cfg.mode = GPIO_MODE_INPUT;
    btn_cfg.pull_up_en = GPIO_PULLUP_DISABLE;
    btn_cfg.pull_down_en = GPIO_PULLDOWN_DISABLE;
    btn_cfg.intr_type = GPIO_INTR_DISABLE;
    return gpio_config(&btn_cfg) == ESP_OK;
}

void setStatusLedLevel(bool on) {
    gpio_set_level(static_cast<gpio_num_t>(PIN_LED_STATUS), on ? 1 : 0);
}

bool readBindWifiButtonPressed() {
    // Active-LOW switch to GND with external 10k pull-up
    return gpio_get_level(static_cast<gpio_num_t>(PIN_BTN_BIND_WIFI)) == 0;
}

bool readPairButtonPressed() {
#ifdef R2MOTE_ROLE_LITE
    return gpio_get_level(static_cast<gpio_num_t>(PIN_BTN_PAIR)) == 0;
#else
    return false;
#endif
}

}  // namespace r2mote::hal
