cmake_minimum_required(VERSION 3.13)

set(PICO_BOARD pico2_w CACHE STRING "Board type")
include(pico_sdk_import.cmake)

project(bt-dongle C CXX ASM)
set(CMAKE_C_STANDARD 11)

pico_sdk_init()

add_subdirectory(bootsel_button)
add_subdirectory(usb_hid)
add_subdirectory(usb_hid_test)
add_subdirectory(bridge)
