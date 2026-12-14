cmake_minimum_required(VERSION 3.13)

# The target is a Pico 2 W (RP2350), not the original Pico W.
set(PICO_BOARD pico2_w CACHE STRING "Board type")

# Needs PICO_SDK_PATH (pico-sdk 2.3.1, the same SDK the BLE demo was validated with;
# ~/pico/pico-sdk-2.3.1 on the development machine).
include(pico_sdk_import.cmake)

project(pico_fun C CXX ASM)
set(CMAKE_C_STANDARD 11)

pico_sdk_init()

add_subdirectory(bootsel_button)
add_subdirectory(usb_hid)
add_subdirectory(usb_hid_test)
add_subdirectory(bridge)
