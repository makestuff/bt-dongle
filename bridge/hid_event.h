#ifndef HID_EVENT_H
#define HID_EVENT_H

// Decoded input events passed from the Bluetooth side to the main loop. Independent of both
// BTstack and TinyUSB.

#include <stdbool.h>
#include <stdint.h>

#define HID_EVENT_MAX_KEYS 6

typedef enum {
    HID_EVENT_KEYBOARD,            // full keyboard state snapshot
    HID_EVENT_CONSUMER,            // consumer-control state (one usage, 0 = released)
    HID_EVENT_SOURCE_CONNECTED,    // keyboard connected and ready
    HID_EVENT_SOURCE_DISCONNECTED, // keyboard gone: everything must be released
} hid_event_type_t;

typedef struct {
    hid_event_type_t type;
    union {
        struct {
            uint8_t modifiers;                // bit 0 LCtrl ... bit 7 RGUI
            bool rollover;                    // keyboard reported ErrorRollOver: keys[] is not valid
            uint8_t keys[HID_EVENT_MAX_KEYS]; // Keyboard page usages, 0 = empty slot
        } keyboard;
        struct {
            uint16_t usage; // Consumer page usage, 0 = released
        } consumer;
    };
} hid_event_t;

#endif
