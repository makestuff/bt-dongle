# BLE keyboard to USB keyboard bridge.
add_executable(ble_usb_bridge
    main.c
    ble_hid_host.c
    hid_report_decoder.c
    hid_event_queue.c
    key_translator.c
    macro_engine.c
    macro_store.c
    macro_config.c
    config_channel.c
    bond_transfer.c
    identity_store.c
)

# btstack_config.h
target_include_directories(ble_usb_bridge PRIVATE ${CMAKE_CURRENT_LIST_DIR})

target_link_libraries(ble_usb_bridge PRIVATE
    pico_stdlib
    pico_cyw43_arch_poll # BTstack runs from cyw43_arch_poll() in the main loop
    pico_btstack_cyw43
    pico_btstack_ble
    bootsel_button
    usb_hid
    hardware_flash
    pico_flash
)

# Bluetooth only: no Wi-Fi network stack (as in pico-examples' "no cyw43 lwip | poll" variant).
target_compile_definitions(ble_usb_bridge PRIVATE CYW43_LWIP=0)

pico_btstack_make_gatt_header(ble_usb_bridge PRIVATE ${CMAKE_CURRENT_LIST_DIR}/bridge_gatt.gatt)

# Console (status, commands) on UART0 (GP0/GP1); USB is the HID device.
pico_enable_stdio_uart(ble_usb_bridge 1)
pico_enable_stdio_usb(ble_usb_bridge 0)

# -DBRIDGE_HCI_DUMP=ON streams every HCI packet to the console (see docs/bridge.md).
option(BRIDGE_HCI_DUMP "Dump HCI packets to the UART console" OFF)
if (BRIDGE_HCI_DUMP)
    target_compile_definitions(ble_usb_bridge PRIVATE WANT_HCI_DUMP=1)
endif()

pico_add_extra_outputs(ble_usb_bridge)
