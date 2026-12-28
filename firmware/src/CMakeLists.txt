idf_component_register(
    SRCS
        "core/r2mote_nvs_schema.cpp"
        "core/r2mote_sentinel.cpp"
        "core/r2mote_button.cpp"
        "core/r2mote_led.cpp"
        "core/r2mote_adc_math.cpp"
        "core/r2mote_protocol.cpp"
        "core/r2mote_crsf_frames.cpp"
        "hal/hal_nvs.cpp"
        "hal/hal_storage.cpp"
        "hal/hal_adc.cpp"
        "hal/hal_gpio.cpp"
        "hal/hal_ota_boot.cpp"
        "hal/hal_elrs_uart.cpp"
        "hal/hal_webserial.cpp"
        "hal/hal_maintenance.cpp"
        "main.cpp"
    INCLUDE_DIRS
        "."
        "../include"
)

target_link_libraries(${COMPONENT_LIB} INTERFACE "-u g_r2mote_image_sentinel")
