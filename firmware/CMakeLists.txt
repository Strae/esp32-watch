# The following five lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.22)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(ESP32WatchPet)

# Fork esp32-watch: the network libraries run only during a sync or an upload, never while
# the screen is drawn, so they are compiled for size (-Os) to leave flash for the apps. The
# graphics (LVGL), the game and the apps keep the project's -O2 for a fluid UI.
foreach(comp mbedtls lwip esp-tls esp_http_client esp_http_server tcp_transport json esp_netif wpa_supplicant fatfs sdmmc)
    if(TARGET __idf_${comp})
        get_target_property(_type __idf_${comp} TYPE)
        if(NOT _type STREQUAL "INTERFACE_LIBRARY")
            target_compile_options(__idf_${comp} PRIVATE -Os)
        endif()
    endif()
endforeach()
foreach(lib mbedtls mbedcrypto mbedx509 everest p256m)
    if(TARGET ${lib})
        target_compile_options(${lib} PRIVATE -Os)
    endif()
endforeach()
