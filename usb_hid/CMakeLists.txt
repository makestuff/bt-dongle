# USB HID keyboard + consumer control device, built on TinyUSB.
# Applications link `usb_hid` and drive it from their main loop with usb_hid_task().
add_library(usb_hid INTERFACE)

target_sources(usb_hid INTERFACE
    ${CMAKE_CURRENT_LIST_DIR}/usb_hid.c
    ${CMAKE_CURRENT_LIST_DIR}/usb_descriptors.c
)

# Also makes tusb_config.h visible to TinyUSB itself.
target_include_directories(usb_hid INTERFACE ${CMAKE_CURRENT_LIST_DIR})

target_compile_definitions(usb_hid INTERFACE CFG_TUSB_OS=OPT_OS_PICO)

target_link_libraries(usb_hid INTERFACE
    tinyusb_device
    pico_unique_id
)
