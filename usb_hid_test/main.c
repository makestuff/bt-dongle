#include <stdio.h>

#include "pico/stdlib.h"
#include "test_harness.h"
#include "usb_hid.h"

// Single main loop: every subsystem gets a non-blocking task function. The BLE milestone adds
// BTstack polling here.
int main(void) {
    stdio_init_all();
    printf("\nusb_hid_test: starting\n");

    usb_hid_init();
    test_harness_init();

    while (true) {
        usb_hid_task();
        test_harness_task();
    }
}
