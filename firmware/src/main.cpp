#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "hal/hal_adc.h"
#include "hal/hal_can_rx.h"
#include "hal/hal_display.h"
#include "hal/hal_elrs_uart.h"
#include "hal/hal_gamepad_lite.h"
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
#include "r2mote_osd.h"
#include "r2mote_sentinel.h"
#include "r2mote_types.h"

namespace {

constexpr const char* kTag = "r2mote_main";

// Static system health state so tasks pinned to CPU1 safely reference it without stack lifetime hazards
r2mote::SystemHealthState s_health{};
TaskHandle_t s_supervisor_task = nullptr;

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
        const R2MoteConfig active_cfg = hal::getActiveConfig();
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
                hal::notifyElrsPowerRail(adc.rail_mv, adc.lite_battery_pct);
            }
        }

        // Non-blocking UART1 parameter discovery & link telemetry in Maintenance Mode
        // (Note: TWAI CAN stays strictly unstarted in Maintenance Mode with GPIO4 locked HIGH)
        hal::pollElrsManagementInMaintenance(now, active_cfg);
        hal::syncElrsHealthSnapshot(now, health);
        health->armed = false;
        health->failsafe_active = true;

        hal::setStatusLedLevel(led.evaluate(now));
        hal::pollWebSerialUart0(*health);

        OsdRenderInput osd_in{};
        osd_in.health = *health;
        osd_in.can_kbps = active_cfg.can_kbps;
        hal::pollDisplayCpu1(now, active_cfg, osd_in);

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
        const R2MoteConfig active_cfg = hal::getActiveConfig();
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
                hal::notifyElrsPowerRail(adc.rail_mv, adc.lite_battery_pct);
                hal::notifyRxCanPowerRail(adc.rail_mv);
            }
        }

#ifdef R2MOTE_ROLE_LITE
        // Sample non-consuming Hop-1 gamepad state & Convention Lock pairing window on R2Mote Lite
        health->gamepad = hal::getLatestGamepadState(now, /*consume_clicks=*/false);
        health->pairing_active = hal::isGamepadPairingActive();
#endif

        // Synchronize CPU1 333 Hz CRSF link stats, DroidTelemetryState, and RX decoded RC snapshot
        hal::syncElrsHealthSnapshot(now, health);

        hal::RxCanRuntimeStatus rx_can_st{};
#ifdef R2MOTE_ROLE_RX
        // Synchronize Hop-2 <250 ms failsafe, 200 ms anti-lurch hold, & CAN-snooped telemetry on RX
        hal::syncRxCanBridgeHealth(now, health, &rx_can_st);
#endif

#ifdef R2MOTE_ROLE_LITE
        // System driving arming requires BOTH fresh anti-lurch-verified Hop-1 gamepad link AND
        // active Hop-2 RF link without failsafe (so bench WebSerial / PAIR / BIND stay operable
        // when a controller is connected with the droid powered off, while locking all buttons
        // whenever actively driving!).
        health->armed = health->gamepad.armed && health->rf_linked && !health->failsafe_active;
#endif

        // Forward PAIR button (GPIO36, 3s hold -> 30s pairing window; ignored when armed!) to CPU0
        hal::pollGamepadSupervisor(now, health->btn_pair_pressed, health->armed);

        // Select status LED pattern from live runtime state
#ifdef R2MOTE_ROLE_RX
        led.setPattern(rx_can_st.recommended_led, now);
#else
        if (health->pairing_active) {
            led.setPattern(LedPattern::PairingDoubleBlink, now);
        } else if (health->armed && health->rf_linked && !health->failsafe_active) {
            led.setPattern(LedPattern::LinkedArmed, now);
        } else if (health->failsafe_active && health->rf_linked) {
            led.setPattern(LedPattern::FailsafeFastBlink, now);
        } else {
            led.setPattern(LedPattern::DisarmedSearching, now);
        }
#endif
        hal::setStatusLedLevel(led.evaluate(now));

        // Service framed WebSerial on UART0 (< 100 ms SLA)
        hal::pollWebSerialUart0(*health);

        // Render shared ~10 Hz diagnostic OSD & disp_sleep_s burn-in controller on CPU1 (0 B when None)
        OsdRenderInput osd_in{};
        osd_in.health = *health;
        osd_in.can_kbps = active_cfg.can_kbps;
        osd_in.rx_anti_lurch_hold = rx_can_st.anti_lurch_hold;
        osd_in.rx_ever_linked = rx_can_st.ever_linked;
        hal::pollDisplayCpu1(now, active_cfg, osd_in);

        // Physical BIND / WIFI tactile button (GPIO35, strictly suppressed when armed!)
        const bool suppress_bind_btn =
            health->armed || rx_can_st.anti_lurch_hold;
        const ButtonEvent ev =
            bind_wifi_btn.update(now, health->btn_bind_wifi_pressed, suppress_bind_btn);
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

void supervisorCpu1Task(void* arg) {
    auto* health = static_cast<r2mote::SystemHealthState*>(arg);
    runNormalSupervisorLoop(health);
    vTaskDelete(nullptr);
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
    s_health = SystemHealthState{};
    s_health.role = activeCompiledRole();
    s_health.mode = enter_maintenance ? OperatingMode::Maintenance : OperatingMode::Normal;
    s_health.failsafe_active = true;
    s_health.armed = false;

    R2MoteConfig cfg{};
    s_health.nvs_ready = hal::initAndLoadNvsConfig(&cfg);
    s_health.littlefs_ready = hal::initLittleFs(&s_health.littlefs_total_bytes,
                                                &s_health.littlefs_used_bytes);
    s_health.adc_ready = hal::initAdcPwr();

    hal::AdcRailTelemetry initial_adc{};
    if (s_health.adc_ready && hal::sampleAdcPwr(&initial_adc)) {
        s_health.power_rail_mv = initial_adc.rail_mv;
        s_health.lite_battery_pct = initial_adc.lite_battery_pct;
        hal::notifyElrsPowerRail(initial_adc.rail_mv, initial_adc.lite_battery_pct);
    }

    // 4. Non-blocking UART0 WebSerial + role UART1 CRSF link check
    const bool uart0_ok = hal::initWebSerialUart0(115200u);
    const bool uart1_ok = hal::initElrsUart1(CrsfConst::kBaudRate);

    // Disabled optional peripherals (disp_type == 0, serial_mode == 0, pwm_en_mask == 0)
    // instantiate nothing here, consuming strictly 0 B of idle heap/RAM.
    (void)hal::initDisplayFromConfig(cfg, hal::millis32());

    const bool all_self_tests_ok =
        gpio_ok && s_health.nvs_ready && s_health.littlefs_ready &&
        s_health.adc_ready && uart0_ok && uart1_ok;
    s_health.self_test_passed = all_self_tests_ok;

    // 5. Confirm Dual-OTA pending-verify boot slot ONLY after all self-tests pass
    hal::verifyAndConfirmOtaBootSlot(all_self_tests_ok,
                                     &s_health.ota_pending_verify,
                                     &s_health.ota_marked_valid);

    ESP_LOGI(kTag,
             "Booted %s (%u MB Flash, v%s) in %s mode | rail=%u mV | free_heap=%u B",
             roleSentinelName(s_health.role),
             static_cast<unsigned>(g_r2mote_image_sentinel.flash_mb),
             g_r2mote_image_sentinel.fw_version,
             enter_maintenance ? "MAINTENANCE" : "NORMAL",
             static_cast<unsigned>(s_health.power_rail_mv),
             static_cast<unsigned>(esp_get_free_heap_size()));

    if (enter_maintenance) {
        // Dedicated Wi-Fi-only Maintenance Mode path:
        //   - NEVER initializes Bluepad32/BTstack so static BTDM DRAM is freed cleanly on Lite!
        //   - NEVER starts TWAI CAN on RX so GPIO4 remains locked recessive HIGH!
        hal::startMaintenanceModeServices(cfg, &s_health);
        runMaintenanceLoop(&s_health);
    } else {
        // Normal Driving Mode path (0 B Wi-Fi initialized):
        //   - CPU0: Bluepad32 + BTstack Dual-Mode (BR/EDR + BLE) wireless gamepad stack (Lite only)
        //   - CPU1: 333 Hz CRSF link + Rumble Engine (prio 6), TWAI CAN Bridge (prio 5, RX only),
        //           and Supervisor / WebSerial / ~10 Hz Diagnostic OSD (prio 3)
        (void)hal::startWirelessGamepadStackCpu0(cfg);
        (void)hal::startElrsCrsfLinkTaskCpu1(cfg);
        (void)hal::startRxCanBridgeTaskCpu1(cfg);
        if (s_health.power_rail_mv > 0u) {
            hal::notifyRxCanPowerRail(s_health.power_rail_mv);
        }
        if (xTaskCreatePinnedToCore(&supervisorCpu1Task,
                                    "r2m_sup_c1",
                                    8192,
                                    &s_health,
                                    3,
                                    &s_supervisor_task,
                                    1 /* Pin supervisor to CPU1 / APP_CPU */) != pdPASS) {
            runNormalSupervisorLoop(&s_health);
        }
    }
}
