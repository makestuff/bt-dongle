// BLE keyboard to USB keyboard bridge for the Pico 2 W.
//
// Data path (one polling loop, no RTOS):
//   cyw43_arch_poll()  BTstack: ble_hid_host decodes reports -> hid_event_queue
//   bridge_task()      hid_event_queue -> key_translator -> macro_engine -> usb_hid API
//   macro_engine_task(), macro_store_task()   macro playback; saving macros set over USB
//   bond_transfer_task(), identity_store_task()   apply an imported identity; persist flash
//   usb_hid_task()     usb_hid report queues -> TinyUSB -> PC

#include <stdio.h>
#include <string.h>

#include "ble_hid_host.h"
#include "bootsel_button.h"
#include "hid_event_queue.h"
#include "bond_transfer.h"
#include "key_translator.h"
#include "config_channel.h"
#include "identity_store.h"
#include "macro_engine.h"
#include "macro_store.h"
#include "pico/cyw43_arch.h"
#include "pico/stdlib.h"
#include "usb_hid.h"

#define PAIRING_WINDOW_MS 60000

static unsigned overflow_count;

// BOOTSEL press: allow a new keyboard to pair.
static void handle_button(void) {
    static absolute_time_t next_poll;
    static bool was_pressed;
    if (!time_reached(next_poll)) return;
    next_poll = make_timeout_time_ms(20);
    bool pressed = bootsel_button_pressed();
    if (pressed && !was_pressed) ble_hid_host_open_pairing_window(PAIRING_WINDOW_MS);
    was_pressed = pressed;
}

// Onboard LED: blinking while the pairing window is open, on while a keyboard is connected.
static void update_led(void) {
    static int shown = -1;
    int on;
    if (ble_hid_host_pairing_window_open()) on = (to_ms_since_boot(get_absolute_time()) / 250) & 1;
    else on = ble_hid_host_connected();
    if (on != shown) {
        cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, on);
        shown = on;
    }
}

static void handle_console(void) {
    int c = getchar_timeout_us(0);
    if (c == 'p') {
        ble_hid_host_open_pairing_window(PAIRING_WINDOW_MS);
    } else if (c == 's') {
        ble_hid_host_print_status();
        printf("usb: %s, host LEDs 0x%02x; queue overflows: %u\n", usb_hid_ready() ? "ready" : "not ready",
               usb_kbd_leds(), overflow_count);
    } else if (c == 'f') {
        ble_hid_host_forget_bonds();
    } else if (c == 'r') {
        ble_hid_host_toggle_report_logging();
    } else if (c == 'm') {
        // m1..m9, m0 = slot 10, m- = 11, m= = 12 (the keys F1..F12 sit above).
        static const char slots[] = "1234567890-=";
        int k = getchar_timeout_us(2000000);
        const char *slot = k > 0 ? strchr(slots, k) : NULL;
        if (!slot || !macro_engine_play((unsigned) (slot - slots))) printf("macro: nothing played\n");
    } else if (c == '?') {
        printf("commands: p = open pairing window (same as BOOTSEL), s = status, f = forget bonds, "
               "r = toggle raw report log, m<1-9,0,-,=> = play macro 1-12\n");
    }
}

static void bridge_task(void) {
    hid_event_t event;

    // Events were dropped, so the source state is unknown: discard what is queued and release
    // everything. The keyboard's next report brings the state back (held keys press again).
    if (hid_event_queue_take_overflow()) {
        while (hid_event_queue_pop(&event)) {}
        key_translator_reset();
        overflow_count++;
        printf("bridge: event queue overflow, released all keys\n");
    }

    while (hid_event_queue_pop(&event)) key_translator_handle(&event);

    ble_hid_host_set_leds(usb_kbd_leds());
    handle_button();
    update_led();
    handle_console();
}

int main(void) {
    stdio_init_all();
    printf("\nble_usb_bridge: starting (press BOOTSEL to pair a new keyboard; commands: p, s, f, ?)\n");

    if (cyw43_arch_init() != 0) {
        printf("ble_usb_bridge: CYW43 init failed\n");
        return 1;
    }
    identity_store_init();
    macro_store_init();
    usb_hid_init();
    config_channel_init();
    ble_hid_host_init();

    while (true) {
        cyw43_arch_poll();
        bridge_task();
        macro_engine_task();
        macro_store_task();
        identity_store_task();
        bond_transfer_task();
        usb_hid_task();
    }
}
