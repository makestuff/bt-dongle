#ifndef USB_HID_H
#define USB_HID_H

// USB HID output: a boot-compatible keyboard interface, a separate consumer-control interface,
// and a vendor-defined configuration channel.
//
// Threading: call every function from the same main-loop context as usb_hid_task(), never from
// an interrupt handler. Producers in other contexts must hand events over through a queue.
//
// Key codes are HID Keyboard/Keypad page usages (HID_KEY_* from TinyUSB's class/hid/hid.h);
// consumer codes are Consumer page usages (HID_USAGE_CONSUMER_*).

#include <stdbool.h>
#include <stdint.h>

#include "class/hid/hid.h"

#define USB_HID_MAX_KEYS 6 // non-modifier keys per keyboard report

// Initialise TinyUSB and connect to the host. Call once at startup.
void usb_hid_init(void);

// Run TinyUSB and send queued reports. Call on every main-loop iteration.
void usb_hid_task(void);

// True when the host has configured the device and the bus is not suspended.
bool usb_hid_ready(void);

// Keyboard. `usage` is HID_KEY_A..HID_KEY_GUI_RIGHT (0x04-0xE7); modifiers 0xE0-0xE7 set the
// modifier byte. Returns false for usages outside that range. Pressing a key that is already
// down, or releasing one that is up, changes nothing. With more than six non-modifier keys down
// the report carries ErrorRollOver (0x01) in every slot, as the HID boot keyboard spec requires.
bool usb_kbd_key_down(uint8_t usage);
bool usb_kbd_key_up(uint8_t usage);

// Release every key and modifier.
void usb_kbd_release_all(void);

// Replace the whole keyboard state: `modifiers` is a KEYBOARD_MODIFIER_* mask and `keys` holds
// up to `count` usages; zeros and codes below 0x04 are ignored. For forwarding complete reports.
void usb_kbd_set_state(uint8_t modifiers, const uint8_t *keys, uint8_t count);

// Host LED state (KEYBOARD_LED_* mask: Num, Caps, Scroll, Compose, Kana).
uint8_t usb_kbd_leds(void);

// Consumer control holds one usage at a time: press replaces it, release clears it.
void usb_consumer_press(uint16_t usage);
void usb_consumer_release(void);

// Vendor configuration channel (interface 2): one 64-byte feature report that host tools write
// with SET_REPORT and read with GET_REPORT. usb_hid only moves the bytes; the application gives
// them meaning. Handlers run inside usb_hid_task(), while the control transfer is in progress,
// so they must return quickly (defer slow work such as flash writes to the main loop).
// `set` receives the bytes the host wrote. `get` fills `data` (USB_HID_VENDOR_REPORT_LEN bytes)
// and returns the length to send, or 0 to refuse the request. Without handlers, both requests
// are refused.
#define USB_HID_VENDOR_REPORT_LEN 64
typedef void (*usb_hid_vendor_set_fn)(const uint8_t *data, uint16_t len);
typedef uint16_t (*usb_hid_vendor_get_fn)(uint8_t *data);
void usb_hid_set_vendor_handlers(usb_hid_vendor_set_fn set, usb_hid_vendor_get_fn get);

#endif
