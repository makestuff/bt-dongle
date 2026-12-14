// Scripted test sequence for the usb_hid layer. Uses only the public usb_hid API, so this file
// and its caller in main.c can be removed without touching the driver.

#include "test_harness.h"

#include <stdio.h>

#include "bootsel_button.h"
#include "pico/stdlib.h"
#include "usb_hid.h"

#define KEY_HOLD_MS 30   // how long a typed key stays down
#define KEY_GAP_MS 40    // pause after releasing a typed key
#define CHORD_HOLD_MS 150 // shorter than any host's auto-repeat delay
#define STEP_PAUSE_MS 1000

typedef enum {
    OP_KEY_DOWN,
    OP_KEY_UP,
    OP_RELEASE_ALL,
    OP_CONSUMER_PRESS,
    OP_CONSUMER_RELEASE,
    OP_LOG,
} op_t;

typedef struct {
    op_t op;
    uint16_t code;
    uint16_t delay_ms; // wait after performing this action
    const char *text;
} action_t;

static action_t script[256];
static unsigned script_len, script_pos;
static bool running;
static absolute_time_t next_action_at;

static const uint8_t ascii_to_hid[128][2] = { HID_ASCII_TO_KEYCODE }; // US layout {shift, key}

static void add(op_t op, uint16_t code, uint16_t delay_ms, const char *text) {
    if (script_len < TU_ARRAY_SIZE(script)) {
        script[script_len++] = (action_t) { op, code, delay_ms, text };
    }
}

static void add_log(const char *text) {
    add(OP_LOG, 0, 0, text);
}

static void add_pause(uint16_t ms) {
    if (script_len) script[script_len - 1].delay_ms += ms;
}

static void add_text(const char *s) {
    for (; *s; s++) {
        bool shift = ascii_to_hid[(uint8_t) *s & 0x7f][0];
        uint8_t key = ascii_to_hid[(uint8_t) *s & 0x7f][1];
        if (shift) add(OP_KEY_DOWN, HID_KEY_SHIFT_LEFT, 0, NULL);
        add(OP_KEY_DOWN, key, KEY_HOLD_MS, NULL);
        add(OP_KEY_UP, key, 0, NULL);
        if (shift) add(OP_KEY_UP, HID_KEY_SHIFT_LEFT, 0, NULL);
        add_pause(KEY_GAP_MS);
    }
}

static void add_tap(uint8_t key) {
    add(OP_KEY_DOWN, key, KEY_HOLD_MS, NULL);
    add(OP_KEY_UP, key, KEY_GAP_MS, NULL);
}

// Press keys in order, hold, release in reverse order.
static void add_combo(const uint8_t *keys, unsigned n) {
    for (unsigned i = 0; i < n; i++) add(OP_KEY_DOWN, keys[i], 20, NULL);
    add_pause(CHORD_HOLD_MS);
    for (unsigned i = n; i-- > 0;) add(OP_KEY_UP, keys[i], 20, NULL);
    add_pause(KEY_GAP_MS);
}

// Press keys in order, hold, then release everything with one report.
static void add_chord(const uint8_t *keys, unsigned n) {
    for (unsigned i = 0; i < n; i++) add(OP_KEY_DOWN, keys[i], 10, NULL);
    add_pause(CHORD_HOLD_MS);
    add(OP_RELEASE_ALL, 0, KEY_GAP_MS, NULL);
}

static void add_consumer_tap(uint16_t usage) {
    add(OP_CONSUMER_PRESS, usage, 100, NULL);
    add(OP_CONSUMER_RELEASE, 0, 400, NULL);
}

static void build_script(void) {
    static const uint8_t ctrl_a[] = { HID_KEY_CONTROL_LEFT, HID_KEY_A };
    static const uint8_t six[] = { HID_KEY_A, HID_KEY_S, HID_KEY_D, HID_KEY_F, HID_KEY_G, HID_KEY_H };
    static const uint8_t shift_six[] = { HID_KEY_SHIFT_LEFT, HID_KEY_Q, HID_KEY_W, HID_KEY_E,
                                         HID_KEY_R, HID_KEY_T, HID_KEY_Y };
    static const uint8_t seven[] = { HID_KEY_Z, HID_KEY_X, HID_KEY_C, HID_KEY_V, HID_KEY_B, HID_KEY_N, HID_KEY_M };
    static const uint8_t ctrl_shift_esc[] = { HID_KEY_CONTROL_LEFT, HID_KEY_SHIFT_LEFT, HID_KEY_ESCAPE };

    script_len = 0;
    add_log("1/9 type \"Hello Pico 2\"");
    add_text("Hello Pico 2");
    add_log("2/9 Enter");
    add_tap(HID_KEY_ENTER);
    add_pause(STEP_PAUSE_MS);
    add_log("3/9 Ctrl+A");
    add_combo(ctrl_a, TU_ARRAY_SIZE(ctrl_a));
    add_pause(STEP_PAUSE_MS);
    add_log("4/9 End, Enter (deselect)");
    add_tap(HID_KEY_END);
    add_tap(HID_KEY_ENTER);
    add_log("5/9 six keys together: asdfgh");
    add_chord(six, TU_ARRAY_SIZE(six));
    add_log("6/9 Shift + six keys together: QWERTY");
    add_chord(shift_six, TU_ARRAY_SIZE(shift_six));
    add_log("7/9 seven keys together: host keeps zxcvbn, ignores m (rollover)");
    add_chord(seven, TU_ARRAY_SIZE(seven));
    add_tap(HID_KEY_ENTER);
    add_pause(STEP_PAUSE_MS);
    add_log("8/9 volume up x2, volume down x2, mute, unmute");
    add_consumer_tap(HID_USAGE_CONSUMER_VOLUME_INCREMENT);
    add_consumer_tap(HID_USAGE_CONSUMER_VOLUME_INCREMENT);
    add_consumer_tap(HID_USAGE_CONSUMER_VOLUME_DECREMENT);
    add_consumer_tap(HID_USAGE_CONSUMER_VOLUME_DECREMENT);
    add_consumer_tap(HID_USAGE_CONSUMER_MUTE);
    add_consumer_tap(HID_USAGE_CONSUMER_MUTE);
    add_pause(STEP_PAUSE_MS);
    add_log("9/9 Ctrl+Shift+Esc (opens Task Manager on Windows)");
    add_combo(ctrl_shift_esc, TU_ARRAY_SIZE(ctrl_shift_esc));
    add(OP_RELEASE_ALL, 0, 0, NULL);
    add_log("done");
}

static void stop(const char *why) {
    running = false;
    usb_kbd_release_all();
    usb_consumer_release();
    printf("test: %s\n", why);
}

static void start(void) {
    if (!usb_hid_ready()) {
        printf("test: USB not ready (not connected, not configured, or suspended)\n");
        return;
    }
    build_script();
    script_pos = 0;
    running = true;
    next_action_at = make_timeout_time_ms(500);
    printf("test: starting sequence (%u actions)\n", script_len);
}

static void hold_keys(void) {
    running = false;
    usb_kbd_key_down(HID_KEY_SHIFT_LEFT);
    usb_kbd_key_down(HID_KEY_A);
    printf("test: holding Left Shift + A until 'x' or reset\n");
}

static void run_next_action(void) {
    const action_t *a = &script[script_pos++];
    switch (a->op) {
    case OP_KEY_DOWN: usb_kbd_key_down((uint8_t) a->code); break;
    case OP_KEY_UP: usb_kbd_key_up((uint8_t) a->code); break;
    case OP_RELEASE_ALL: usb_kbd_release_all(); break;
    case OP_CONSUMER_PRESS: usb_consumer_press(a->code); break;
    case OP_CONSUMER_RELEASE: usb_consumer_release(); break;
    case OP_LOG: printf("test: %s\n", a->text); break;
    }
    next_action_at = make_timeout_time_ms(a->delay_ms);
    if (script_pos == script_len) running = false;
}

static void print_help(void) {
    printf("test: commands: t = run sequence, h = hold Shift+A, x = stop and release all, "
           "? = help (BOOTSEL also starts/stops the sequence)\n");
}

void test_harness_init(void) {
    print_help();
}

void test_harness_task(void) {
    static absolute_time_t next_button_poll;
    static bool button_was_pressed;
    static uint8_t last_leds;

    int c = getchar_timeout_us(0);
    if (c == 't' && !running) start();
    else if (c == 'h') hold_keys();
    else if (c == 'x') stop("stopped, all keys released");
    else if (c == '?') print_help();

    if (time_reached(next_button_poll)) {
        next_button_poll = make_timeout_time_ms(20);
        bool pressed = bootsel_button_pressed();
        if (pressed && !button_was_pressed) {
            if (running) stop("stopped by BOOTSEL, all keys released");
            else start();
        }
        button_was_pressed = pressed;
    }

    uint8_t leds = usb_kbd_leds();
    if (leds != last_leds) {
        printf("test: host LEDs 0x%02x (Num %d, Caps %d, Scroll %d)\n", leds, !!(leds & KEYBOARD_LED_NUMLOCK),
               !!(leds & KEYBOARD_LED_CAPSLOCK), !!(leds & KEYBOARD_LED_SCROLLLOCK));
        last_leds = leds;
    }

    if (running && time_reached(next_action_at)) {
        if (!usb_hid_ready()) stop("USB went away, sequence aborted");
        else run_next_action();
    }
}
