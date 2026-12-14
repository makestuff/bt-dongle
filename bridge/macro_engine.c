#include "macro_engine.h"

#include <string.h>

#include "macro_store.h"
#include "pico/time.h"
#include "usb_hid.h"

// Per keystroke: key held for HOLD_MS, then GAP_MS with nothing pressed (about 50 characters
// per second). The gap also separates repeated characters, such as "ll", into distinct presses.
#define HOLD_MS 10
#define GAP_MS 10

#define TRIGGER_MODIFIER KEYBOARD_MODIFIER_RIGHTCTRL
#define MAX_RESTORE_KEYS 16

// Keys physically held on the source keyboard, whether or not USB shows them.
static uint8_t phys_modifiers;
static uint32_t phys_keys[256 / 32];

static bool playing;
static bool key_held; // the current keystroke is pressed on USB
static const uint8_t *strokes;
static uint8_t stroke_count, stroke_pos;
static absolute_time_t next_step;

static bool is_modifier(uint8_t usage) {
    return usage >= HID_KEY_CONTROL_LEFT && usage <= HID_KEY_GUI_RIGHT;
}

// Returns the macro slot that `usage` triggers with the current modifiers, or -1.
static int trigger_slot(uint8_t usage) {
    if (!(phys_modifiers & TRIGGER_MODIFIER) || usage < HID_KEY_F1 || usage > HID_KEY_F12) return -1;
    return usage - HID_KEY_F1;
}

// Hand USB back to the physical keyboard: exactly the keys still held are down.
static void finish(void) {
    uint8_t keys[MAX_RESTORE_KEYS];
    uint8_t count = 0;
    for (unsigned usage = 0; usage < 256 && count < MAX_RESTORE_KEYS; usage++) {
        if (phys_keys[usage / 32] & (1u << (usage % 32))) keys[count++] = (uint8_t) usage;
    }
    playing = false;
    usb_kbd_set_state(phys_modifiers, keys, count);
}

bool macro_engine_play(unsigned slot) {
    const uint8_t *macro;
    uint8_t len = macro_store_get(slot, &macro);
    if (playing || len == 0 || !usb_hid_ready()) return false;

    // Release whatever the host sees (at least the trigger's Right Ctrl), so the macro types
    // plain characters, and give the host one gap to see that before the first keystroke.
    usb_kbd_release_all();
    strokes = macro;
    stroke_count = len;
    stroke_pos = 0;
    key_held = false;
    playing = true;
    next_step = make_timeout_time_ms(GAP_MS);
    return true;
}

void macro_engine_key_down(uint8_t usage) {
    if (is_modifier(usage)) {
        phys_modifiers |= (uint8_t) (1u << (usage - HID_KEY_CONTROL_LEFT));
        if (!playing) usb_kbd_key_down(usage);
        return;
    }

    int slot = trigger_slot(usage);
    const uint8_t *unused;
    if (slot >= 0 && macro_store_get((unsigned) slot, &unused)) {
        // Bound trigger: never forwarded, and not recorded as held, so it is not restored.
        // Pressed during playback, it is ignored.
        if (!playing) macro_engine_play((unsigned) slot);
        return;
    }

    phys_keys[usage / 32] |= 1u << (usage % 32);
    if (!playing) usb_kbd_key_down(usage);
}

void macro_engine_key_up(uint8_t usage) {
    if (is_modifier(usage)) {
        phys_modifiers &= (uint8_t) ~(1u << (usage - HID_KEY_CONTROL_LEFT));
    } else {
        phys_keys[usage / 32] &= ~(1u << (usage % 32));
    }
    // A swallowed trigger is not down on USB, so releasing it there changes nothing.
    if (!playing) usb_kbd_key_up(usage);
}

void macro_engine_reset(void) {
    playing = false;
    phys_modifiers = 0;
    memset(phys_keys, 0, sizeof(phys_keys));
    usb_kbd_release_all();
}

void macro_engine_task(void) {
    if (!playing) return;
    if (!usb_hid_ready()) { // host gone or asleep: abandon the rest of the macro
        finish();
        return;
    }
    if (!time_reached(next_step)) return;

    if (stroke_pos == stroke_count) {
        finish();
        return;
    }
    uint8_t stroke = strokes[stroke_pos];
    uint8_t usage = stroke & MACRO_STROKE_USAGE_MASK;
    if (!key_held) {
        if (stroke & MACRO_STROKE_SHIFT) usb_kbd_key_down(HID_KEY_SHIFT_LEFT);
        usb_kbd_key_down(usage);
        key_held = true;
        next_step = make_timeout_time_ms(HOLD_MS);
    } else {
        usb_kbd_key_up(usage);
        if (stroke & MACRO_STROKE_SHIFT) usb_kbd_key_up(HID_KEY_SHIFT_LEFT);
        key_held = false;
        stroke_pos++;
        next_step = make_timeout_time_ms(GAP_MS);
    }
}
