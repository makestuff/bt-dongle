#ifndef BLE_HID_HOST_H
#define BLE_HID_HOST_H

// BLE HID-over-GATT host: finds, pairs, bonds with and reconnects to a BLE keyboard, decodes its
// input reports and pushes hid_event_t to hid_event_queue. All functions run in the main loop
// (BTstack runs from cyw43_arch_poll() in the same loop).

#include <stdbool.h>
#include <stdint.h>

// Start BTstack. Call once, after cyw43_arch_init().
void ble_hid_host_init(void);

// Accept a new (unbonded) keyboard in pairing mode for the next `ms` milliseconds; a successful
// pairing closes the window early. Bonded keyboards reconnect at any time.
void ble_hid_host_open_pairing_window(uint32_t ms);
bool ble_hid_host_pairing_window_open(void);

// True while a keyboard is connected and its reports are being received.
bool ble_hid_host_connected(void);

// Forward the host's keyboard LED state (KEYBOARD_LED_* mask) to the keyboard when connected.
// Call whenever convenient; it only writes when the value changes and the keyboard is ready.
void ble_hid_host_set_leds(uint8_t leds);

// Disconnect and delete all bonds, so the next keyboard in pairing mode is paired.
void ble_hid_host_forget_bonds(void);

// Toggle printing every raw input report (report ID first) to stdout, for diagnostics.
void ble_hid_host_toggle_report_logging(void);

// Print the connection state to stdout.
void ble_hid_host_print_status(void);

#endif
