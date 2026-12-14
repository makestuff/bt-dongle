# Standalone USB HID test firmware: the usb_hid library plus a scripted test sequence.
add_executable(usb_hid_test
    main.c
    test_harness.c
)

target_link_libraries(usb_hid_test PRIVATE
    pico_stdlib
    bootsel_button
    usb_hid
)

# Logs and test commands go over UART0 (GP0/GP1, the debug probe's serial port);
# USB is taken by the HID device.
pico_enable_stdio_uart(usb_hid_test 1)
pico_enable_stdio_usb(usb_hid_test 0)

pico_add_extra_outputs(usb_hid_test)
