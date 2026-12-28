cmake_minimum_required(VERSION 3.16.0)

if(R2MOTE_TARGET_VARIANT STREQUAL "lite_4mb")
    set(SDKCONFIG_DEFAULTS
        "cfg/sdkconfig.common"
        "cfg/sdkconfig.lite"
        "cfg/sdkconfig.4mb"
    )
elseif(R2MOTE_TARGET_VARIANT STREQUAL "lite_8mb")
    set(SDKCONFIG_DEFAULTS
        "cfg/sdkconfig.common"
        "cfg/sdkconfig.lite"
        "cfg/sdkconfig.8mb"
    )
elseif(R2MOTE_TARGET_VARIANT STREQUAL "rx_4mb")
    set(SDKCONFIG_DEFAULTS
        "cfg/sdkconfig.common"
        "cfg/sdkconfig.rx"
        "cfg/sdkconfig.4mb"
    )
elseif(R2MOTE_TARGET_VARIANT STREQUAL "rx_8mb")
    set(SDKCONFIG_DEFAULTS
        "cfg/sdkconfig.common"
        "cfg/sdkconfig.rx"
        "cfg/sdkconfig.8mb"
    )
else()
    message(FATAL_ERROR "R2MOTE_TARGET_VARIANT must be set to lite_4mb, lite_8mb, rx_4mb, or rx_8mb")
endif()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(r2mote)
