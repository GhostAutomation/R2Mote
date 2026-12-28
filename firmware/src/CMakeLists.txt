set(r2mote_srcs
    "core/r2mote_nvs_schema.cpp"
    "core/r2mote_sentinel.cpp"
    "core/r2mote_button.cpp"
    "core/r2mote_led.cpp"
    "core/r2mote_adc_math.cpp"
    "core/r2mote_protocol.cpp"
    "core/r2mote_crsf_frames.cpp"
    "core/r2mote_crsf_link.cpp"
    "core/r2mote_rumble.cpp"
    "core/r2mote_gamepad.cpp"
    "core/r2mote_rx_bridge.cpp"
    "core/r2mote_osd.cpp"
    "hal/hal_nvs.cpp"
    "hal/hal_storage.cpp"
    "hal/hal_adc.cpp"
    "hal/hal_gpio.cpp"
    "hal/hal_ota_boot.cpp"
    "hal/hal_elrs_uart.cpp"
    "hal/hal_can_rx.cpp"
    "hal/hal_display.cpp"
    "hal/hal_webserial.cpp"
    "hal/hal_maintenance.cpp"
    "hal/hal_gamepad_lite.cpp"
    "main.cpp"
)

idf_component_register(
    SRCS
        ${r2mote_srcs}
    INCLUDE_DIRS
        "."
        "../include"
    PRIV_REQUIRES
        driver
        esp_adc
        esp_wifi
        esp_http_server
        esp_netif
        esp_event
        app_update
        esp_partition
        bootloader_support
        nvs_flash
        esp_timer
        lwip
)

# Resolves in both ESP-IDF Pass-1 requirements expansion and Pass-2 build:
# bluepad32 & btstack exist in BUILD_COMPONENTS on Lite targets only.
idf_component_optional_requires(PRIVATE bluepad32 btstack bt)

target_link_libraries(${COMPONENT_LIB} INTERFACE "-u g_r2mote_image_sentinel")
