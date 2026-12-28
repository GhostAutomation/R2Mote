#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "hal/hal_adc.h"
#include "hal/hal_elrs_uart.h"
#include "hal/hal_gpio.h"
#include "hal/hal_maintenance.h"
#include "hal/hal_nvs.h"
#include "hal/hal_ota_boot.h"
#include "hal/hal_storage.h"
#include "hal/hal_webserial.h"
#include "pins_common.h"
#include "r2mote_button.h"
#include "r2mote_led.h"
#include "r2mote_nvs.h"
#include "r2mote_sentinel.h"
#include "r2mote_types.h"

namespace {

constexpr const char* kTag = "r2mote_main";

void runMaintenanceLoop(r2mote::SystemHealthState* health) {
    using namespace r2mote;

    StatusLedEngine led;
    led.setPattern(LedPattern::MaintenanceBreathingOrPulse, hal::millis32());

    // Guard against residual finger press from the 5s hold that triggered the <300ms warm reboot
    ButtonHoldFsm exit_btn(ButtonHoldFsm::kBindWifiHoldMs);
    exit_btn.reset(hal::millis32(), hal::readBindWifiButtonPressed());

    uint32_t last_adc_ms = 0;

    while (true) {
        const uint32_t now = hal::millis32();
        health->uptime_ms = now;
        health->btn_bind_wifi_pressed = hal::readBindWifiButtonPressed();
        health->btn_pair_pressed = hal::readPairButtonPressed();
        health->free_heap_bytes = esp_get_free_heap_size();
        health->min_free_heap_bytes = esp_get_minimum_free_heap_size();
        health->maintenance_idle_remaining_ms = hal::getMaintenanceIdleRemainingMs(now);

        if (static_cast<uint32_t>(now - last_adc_ms) >= 250u) {
            last_adc_ms = now;
            hal::AdcRailTelemetry adc{};
            if (hal::sampleAdcPwr(&adc)) {
                health->power_rail_mv = adc.rail_mv;
                health->lite_battery_pct = adc.lite_battery_pct;
            }
        }

        hal::setStatusLedLevel(led.evaluate(now));
        hal::pollWebSerialUart0(*health);

        // Short press on BIND / WIFI exits Maintenance Mode back to normal driving mode
        const ButtonEvent ev = exit_btn.update(now, health->btn_bind_wifi_pressed, /*is_armed=*/false);
        if (ev == ButtonEvent::ShortPress || ev == ButtonEvent::LongHold) {
            ESP_LOGI(kTag, "BIND/WIFI pressed in Maintenance Mode; warm-rebooting to Normal Mode");
            hal::rebootNormalNow();
        }

        // Auto-exit after 5 minutes (300,000 ms) of zero HTTP activity
        if (hal::shouldAutoExitMaintenanceMode(now)) {
            ESP_LOGI(kTag, "Maintenance Mode idle for 5 minutes; warm-rebooting to Normal Mode");
            hal::rebootNormalNow();
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

void runNormalSupervisorLoop(r2mote::SystemHealthState* health) {
    using namespace r2mote;

    StatusLedEngine led;
    led.setPattern(LedPattern::DisarmedSearching, hal::millis32());

    ButtonHoldFsm bind_wifi_btn(ButtonHoldFsm::kBindWifiHoldMs);
    bind_wifi_btn.reset(hal::millis32(), hal::readBindWifiButtonPressed());

    uint32_t last_adc_ms = 0;

    while (true) {
        const uint32_t now = hal::millis32();
        health->uptime_ms = now;
        health->btn_bind_wifi_pressed = hal::readBindWifiButtonPressed();
        health->btn_pair_pressed = hal::readPairButtonPressed();
        health->free_heap_bytes = esp_get_free_heap_size();
        health->min_free_heap_bytes = esp_get_minimum_free_heap_size();

        if (static_cast<uint32_t>(now - last_adc_ms) >= 200u) {
            last_adc_ms = now;
            hal::AdcRailTelemetry adc{};
            if (hal::sampleAdcPwr(&adc)) {
                health->power_rail_mv = adc.rail_mv;
                health->lite_battery_pct = adc.lite_battery_pct;
            }
        }

        // Select status LED pattern from live runtime state
        if (health->pairing_active) {
            led.setPattern(LedPattern::PairingDoubleBlink, now);
        } else if (health->armed && health->rf_linked && !health->failsafe_active) {
            led.setPattern(LedPattern::LinkedArmed, now);
        } else if (health->failsafe_active && health->rf_linked) {
            led.setPattern(LedPattern::FailsafeFastBlink, now);
        } else {
            led.setPattern(LedPattern::DisarmedSearching, now);
        }
        hal::setStatusLedLevel(led.evaluate(now));

        // Service framed WebSerial on UART0 (< 100 ms SLA)
        hal::pollWebSerialUart0(*health);

        // Physical BIND / WIFI tactile button (GPIO35, strictly suppressed when armed!)
        const ButtonEvent ev =
            bind_wifi_btn.update(now, health->btn_bind_wifi_pressed, health->armed);
        if (ev == ButtonEvent::ShortPress) {
            ESP_LOGI(kTag, "Disarmed short press on BIND/WIFI -> sending CRSF RX_BIND");
            hal::sendElrsRxBindCommand();
        } else if (ev == ButtonEvent::LongHold) {
            ESP_LOGI(kTag, "Disarmed 5s hold on BIND/WIFI -> <300ms warm reboot to Maintenance Mode");
            hal::rebootIntoMaintenanceModeNow(MaintenanceEntryReason::ButtonHold5s);
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

}  // namespace

extern "C" void app_main(void) {
    using namespace r2mote;

    // 1. Safe physical pin state BEFORE any flash/radio initialization
    hal::lockRxOutputsInFailsafe();
    const bool gpio_ok = hal::initUiGpios();
    hal::setStatusLedLevel(true);  // Booting pattern (solid ON during self-test)

    // 2. Check and immediately clear RTC_NOINIT_ATTR Maintenance Mode warm-reboot token
    MaintenanceEntryReason maint_reason = MaintenanceEntryReason::None;
    const bool enter_maintenance = hal::consumeMaintenanceBootToken(&maint_reason);

    // 3. Core self-tests: NVS ("r2mote" @ 0x9000), LittleFS ("/lfs"), and calibrated ADC_PWR (GPIO34)
    SystemHealthState health{};
    health.role = activeCompiledRole();
    health.mode = enter_maintenance ? OperatingMode::Maintenance : OperatingMode::Normal;
    health.failsafe_active = true;
    health.armed = false;

    R2MoteConfig cfg{};
    health.nvs_ready = hal::initAndLoadNvsConfig(&cfg);
    health.littlefs_ready = hal::initLittleFs(&health.littlefs_total_bytes,
                                              &health.littlefs_used_bytes);
    health.adc_ready = hal::initAdcPwr();

    hal::AdcRailTelemetry initial_adc{};
    if (health.adc_ready && hal::sampleAdcPwr(&initial_adc)) {
        health.power_rail_mv = initial_adc.rail_mv;
        health.lite_battery_pct = initial_adc.lite_battery_pct;
    }

    // 4. Non-blocking UART0 WebSerial + role UART1 CRSF link check
    const bool uart0_ok = hal::initWebSerialUart0(115200u);
    const bool uart1_ok = hal::initElrsUart1(420000u);

    // Disabled optional peripherals (disp_type == 0, serial_mode == 0, pwm_en_mask == 0)
    // intentionally instantiate nothing here, consuming 0 B of idle heap/RAM.
    const bool all_self_tests_ok =
        gpio_ok && health.nvs_ready && health.littlefs_ready &&
        health.adc_ready && uart0_ok && uart1_ok;
    health.self_test_passed = all_self_tests_ok;

    // 5. Confirm Dual-OTA pending-verify boot slot ONLY after all self-tests pass
    hal::verifyAndConfirmOtaBootSlot(all_self_tests_ok,
                                     &health.ota_pending_verify,
                                     &health.ota_marked_valid);

    ESP_LOGI(kTag,
             "Booted %s (%u MB Flash, v%s) in %s mode | rail=%u mV | free_heap=%u B",
             roleSentinelName(health.role),
             static_cast<unsigned>(g_r2mote_image_sentinel.flash_mb),
             g_r2mote_image_sentinel.fw_version,
             enter_maintenance ? "MAINTENANCE" : "NORMAL",
             static_cast<unsigned>(health.power_rail_mv),
             static_cast<unsigned>(esp_get_free_heap_size()));

    if (enter_maintenance) {
        // Dedicated Wi-Fi-only Maintenance Mode path (skips ALL BTDM/Bluepad32 initialization!)
        hal::startMaintenanceModeServices(cfg, &health);
        runMaintenanceLoop(&health);
    } else {
        // Normal Driving Mode path (0 B Wi-Fi initialized; ready for #14/#15/#16 tasks)
        runNormalSupervisorLoop(&health);
    }
}
