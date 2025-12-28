# Set minimum required version of CMake
cmake_minimum_required(VERSION 3.13)

# Initialize pico-sdk from local submodule
# Note: this must happen before project()
include(pico-sdk/pico_sdk_init.cmake)

# Set the project name and languages
project(rpi-pico-test C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

# Initialize the Raspberry Pi Pico SDK
pico_sdk_init()

# WiFi credentials - pass via cmake command line
# cmake -DWIFI_SSID="YourSSID" -DWIFI_PASSWORD="YourPassword" ..
if(NOT DEFINED WIFI_SSID)
    set(WIFI_SSID "your_ssid")
    message(WARNING "WIFI_SSID not set, using default")
endif()
if(NOT DEFINED WIFI_PASSWORD)
    set(WIFI_PASSWORD "your_password")
    message(WARNING "WIFI_PASSWORD not set, using default")
endif()

# MQTT configuration - pass via cmake command line
# cmake -DMQTT_BROKER="homeassistant.localdomain" -DMQTT_USER="user" -DMQTT_PASSWORD="pass" ..
if(NOT DEFINED MQTT_BROKER)
    set(MQTT_BROKER "homeassistant.localdomain")
endif()
if(NOT DEFINED MQTT_PORT)
    set(MQTT_PORT 1883)
endif()
if(NOT DEFINED MQTT_USER)
    set(MQTT_USER "")
endif()
if(NOT DEFINED MQTT_PASSWORD)
    set(MQTT_PASSWORD "")
endif()

# Add executable (source files)
add_executable(${PROJECT_NAME}
    src/main.c
    src/bms.c
    src/relay.c
    src/config.c
    src/mqtt_ha.c
    src/ssd1306.c
)

# Compile definitions for WiFi and MQTT
target_compile_definitions(${PROJECT_NAME} PRIVATE
    WIFI_SSID=\"${WIFI_SSID}\"
    WIFI_PASSWORD=\"${WIFI_PASSWORD}\"
    CYW43_HOST_NAME=\"PicoBMS\"
    MQTT_BROKER=\"${MQTT_BROKER}\"
    MQTT_PORT=${MQTT_PORT}
    MQTT_USER=\"${MQTT_USER}\"
    MQTT_PASSWORD=\"${MQTT_PASSWORD}\"
)

# Include directories
target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/src
    ${PICO_LWIP_CONTRIB_PATH}/apps/httpd
    ${CMAKE_BINARY_DIR}/generated
)

# Enable USB serial output (for debugging via USB)
pico_enable_stdio_usb(${PROJECT_NAME} 1)
pico_enable_stdio_uart(${PROJECT_NAME} 0)

# Link libraries
target_link_libraries(${PROJECT_NAME}
    pico_stdlib
    pico_cyw43_arch_lwip_poll
    pico_lwip_http
    pico_lwip_mqtt
    hardware_i2c
    hardware_flash
    hardware_sync
)

# HTTPD content - generate from HTML files
pico_add_library(pico_httpd_content NOFLAG)
pico_set_lwip_httpd_content(pico_httpd_content INTERFACE
    ${CMAKE_CURRENT_LIST_DIR}/src/content/index.shtml
    ${CMAKE_CURRENT_LIST_DIR}/src/content/data.shtml
    ${CMAKE_CURRENT_LIST_DIR}/src/content/relay.shtml
    ${CMAKE_CURRENT_LIST_DIR}/src/content/relay_data.shtml
    ${CMAKE_CURRENT_LIST_DIR}/src/content/404.html
)
target_link_libraries(${PROJECT_NAME} pico_httpd_content)

# Create map/bin/hex/uf2 files
pico_add_extra_outputs(${PROJECT_NAME})

# Print build info
message(STATUS "")
message(STATUS "=============================================================")
message(STATUS "Build for Raspberry Pi Pico W - Battery Monitor + Relay")
message(STATUS "WiFi SSID: ${WIFI_SSID}")
message(STATUS "=============================================================")
message(STATUS "")
