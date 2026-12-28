cmake_minimum_required(VERSION 3.16.0)

set(R2MOTE_IS_LITE_VARIANT OFF)

if(R2MOTE_TARGET_VARIANT STREQUAL "lite_4mb")
    set(R2MOTE_IS_LITE_VARIANT ON)
    set(SDKCONFIG_DEFAULTS
        "${CMAKE_CURRENT_SOURCE_DIR}/cfg/sdkconfig.common"
        "${CMAKE_CURRENT_SOURCE_DIR}/cfg/sdkconfig.lite"
        "${CMAKE_CURRENT_SOURCE_DIR}/cfg/sdkconfig.4mb"
    )
elseif(R2MOTE_TARGET_VARIANT STREQUAL "lite_8mb")
    set(R2MOTE_IS_LITE_VARIANT ON)
    set(SDKCONFIG_DEFAULTS
        "${CMAKE_CURRENT_SOURCE_DIR}/cfg/sdkconfig.common"
        "${CMAKE_CURRENT_SOURCE_DIR}/cfg/sdkconfig.lite"
        "${CMAKE_CURRENT_SOURCE_DIR}/cfg/sdkconfig.8mb"
    )
elseif(R2MOTE_TARGET_VARIANT STREQUAL "rx_4mb")
    set(SDKCONFIG_DEFAULTS
        "${CMAKE_CURRENT_SOURCE_DIR}/cfg/sdkconfig.common"
        "${CMAKE_CURRENT_SOURCE_DIR}/cfg/sdkconfig.rx"
        "${CMAKE_CURRENT_SOURCE_DIR}/cfg/sdkconfig.4mb"
    )
elseif(R2MOTE_TARGET_VARIANT STREQUAL "rx_8mb")
    set(SDKCONFIG_DEFAULTS
        "${CMAKE_CURRENT_SOURCE_DIR}/cfg/sdkconfig.common"
        "${CMAKE_CURRENT_SOURCE_DIR}/cfg/sdkconfig.rx"
        "${CMAKE_CURRENT_SOURCE_DIR}/cfg/sdkconfig.8mb"
    )
else()
    message(FATAL_ERROR "R2MOTE_TARGET_VARIANT must be set to lite_4mb, lite_8mb, rx_4mb, or rx_8mb")
endif()

# Strictly isolate Bluepad32 + BTstack components to R2Mote Lite builds ONLY so
# R2Mote RX (rx_4mb / rx_8mb) discovers, compiles, and links ZERO Bluetooth code.
if(R2MOTE_IS_LITE_VARIANT)
    set(BLUEPAD32_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/components/vendor/bluepad32")
    set(BTSTACK_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/components/vendor/btstack")
    set(ENV{BTSTACK_ROOT} "${BTSTACK_ROOT}")

    if(NOT EXISTS "${BLUEPAD32_ROOT}/src/components/bluepad32/CMakeLists.txt" OR
       NOT EXISTS "${BTSTACK_ROOT}/port/esp32/components/btstack/cmake/BTstack_project.cmake")
        message(FATAL_ERROR
            "Bluepad32 / BTstack sources not found under firmware/components/vendor/. "
            "Run 'python3 scripts/setup_bluepad32.py' from firmware/ before building lite targets.")
    endif()

    list(APPEND EXTRA_COMPONENT_DIRS "${BLUEPAD32_ROOT}/src/components")
endif()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

if(R2MOTE_IS_LITE_VARIANT)
    include("${BTSTACK_ROOT}/port/esp32/components/btstack/cmake/BTstack_project.cmake")
endif()

project(r2mote)
