#include "key_translator.h"

#include <stdbool.h>
#include <string.h>

#include "macro_engine.h"
#include "usb_hid.h"

// Source state as of the last event.
static uint8_t modifiers;
static uint8_t keys[HID_EVENT_MAX_KEYS];
static uint16_t consumer_usage;

static bool contains(const uint8_t *list, uint8_t key) {
    for (unsigned i = 0; i < HID_EVENT_MAX_KEYS; i++) {
        if (list[i] == key) return true;
    }
    return false;
}

static void handle_keyboard(uint8_t new_modifiers, bool rollover, const uint8_t *new_keys) {
    // ErrorRollOver means "too many keys to report": keep the previous keys, as USB hosts do.
    if (rollover) new_keys = keys;

    // Releases first, keys before modifiers; then presses, modifiers before keys. So Shift+H
    // arriving in one report reaches the host as Shift down, H down.
    for (unsigned i = 0; i < HID_EVENT_MAX_KEYS; i++) {
        if (keys[i] && !contains(new_keys, keys[i])) macro_engine_key_up(keys[i]);
    }
    for (unsigned bit = 0; bit < 8; bit++) {
        if ((modifiers & ~new_modifiers) & (1u << bit)) macro_engine_key_up((uint8_t) (HID_KEY_CONTROL_LEFT + bit));
    }
    for (unsigned bit = 0; bit < 8; bit++) {
        if ((new_modifiers & ~modifiers) & (1u << bit)) macro_engine_key_down((uint8_t) (HID_KEY_CONTROL_LEFT + bit));
    }
    for (unsigned i = 0; i < HID_EVENT_MAX_KEYS; i++) {
        if (new_keys[i] && !contains(keys, new_keys[i])) macro_engine_key_down(new_keys[i]);
    }

    modifiers = new_modifiers;
    if (new_keys != keys) memcpy(keys, new_keys, sizeof(keys));
}

static void handle_consumer(uint16_t usage) {
    if (usage == consumer_usage) return;
    if (consumer_usage) usb_consumer_release();
    if (usage) usb_consumer_press(usage);
    consumer_usage = usage;
}

void key_translator_handle(const hid_event_t *event) {
    switch (event->type) {
    case HID_EVENT_KEYBOARD:
        handle_keyboard(event->keyboard.modifiers, event->keyboard.rollover, event->keyboard.keys);
        break;
    case HID_EVENT_CONSUMER:
        handle_consumer(event->consumer.usage);
        break;
    case HID_EVENT_SOURCE_CONNECTED:
    case HID_EVENT_SOURCE_DISCONNECTED:
        key_translator_reset();
        break;
    }
}

void key_translator_reset(void) {
    modifiers = 0;
    memset(keys, 0, sizeof(keys));
    consumer_usage = 0;
    macro_engine_reset();
    usb_consumer_release();
}
