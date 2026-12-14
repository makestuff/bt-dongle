#ifndef TEST_HARNESS_H
#define TEST_HARNESS_H

// Scripted keyboard/consumer test sequence driven through the usb_hid API.
// Started by the BOOTSEL button or by commands on the UART console; never starts by itself.

void test_harness_init(void);

// Non-blocking; call on every main-loop iteration.
void test_harness_task(void);

#endif
