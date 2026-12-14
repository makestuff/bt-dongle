// USB HID output layer: keeps the logical keyboard and consumer state, queues one report
// snapshot per state change, and sends queued reports from usb_hid_task().

#include "usb_hid.h"

#include <string.h>

#include "tusb.h"
#include "usb_descriptors.h"

#define KEY_ERROR_ROLLOVER 0x01
#define KBD_QUEUE_LEN 32
#define CONSUMER_QUEUE_LEN 8

// Logical state, as the application last set it.
static uint8_t kbd_modifiers;
static uint32_t kbd_down[256 / 32]; // bitmap of non-modifier usages
static uint16_t consumer_usage;

// Reports waiting for the host. Every state change queues one snapshot, so a press and release
// made between two polls still reach the host as two reports. When a queue is full the newest
// entry is overwritten, which drops an intermediate state but always delivers the final one.
static hid_keyboard_report_t kbd_queue[KBD_QUEUE_LEN];
static uint8_t kbd_head, kbd_count;
static uint16_t consumer_queue[CONSUMER_QUEUE_LEN];
static uint8_t consumer_head, consumer_count;

// Last reports the host received.
static hid_keyboard_report_t kbd_sent;
static uint16_t consumer_sent;

static uint8_t host_leds;

static usb_hid_vendor_set_fn vendor_set;
static usb_hid_vendor_get_fn vendor_get;

// Set by TinyUSB callbacks (which run inside tud_task()), handled in usb_hid_task().
static bool bus_reset_pending;   // mounted, unmounted or bus reset: the host forgot all keys
static bool bus_suspend_pending; // suspended: release everything once the host resumes

static bool is_modifier(uint8_t usage) {
    return usage >= HID_KEY_CONTROL_LEFT && usage <= HID_KEY_GUI_RIGHT;
}

static bool is_key(uint8_t usage) {
    return usage >= HID_KEY_A && usage < HID_KEY_CONTROL_LEFT;
}

static void build_kbd_report(hid_keyboard_report_t *report) {
    memset(report, 0, sizeof(*report));
    report->modifier = kbd_modifiers;
    uint8_t count = 0;
    for (unsigned usage = HID_KEY_A; usage < HID_KEY_CONTROL_LEFT; usage++) {
        if (!(kbd_down[usage / 32] & (1u << (usage % 32)))) continue;
        if (count == USB_HID_MAX_KEYS) {
            memset(report->keycode, KEY_ERROR_ROLLOVER, sizeof(report->keycode));
            break;
        }
        report->keycode[count++] = (uint8_t) usage;
    }
}

static void queue_kbd_report(void) {
    if (!tud_mounted()) return; // nothing to tell; state is cleared when the host mounts us

    hid_keyboard_report_t report;
    build_kbd_report(&report);

    hid_keyboard_report_t *newest = kbd_count ? &kbd_queue[(kbd_head + kbd_count - 1) % KBD_QUEUE_LEN] : NULL;
    if (memcmp(&report, newest ? newest : &kbd_sent, sizeof(report)) == 0) return;

    if (kbd_count == KBD_QUEUE_LEN) {
        *newest = report;
    } else {
        kbd_queue[(kbd_head + kbd_count) % KBD_QUEUE_LEN] = report;
        kbd_count++;
    }
}

static void queue_consumer_report(void) {
    if (!tud_mounted()) return;

    uint16_t *newest = consumer_count ? &consumer_queue[(consumer_head + consumer_count - 1) % CONSUMER_QUEUE_LEN] : NULL;
    if (consumer_usage == (newest ? *newest : consumer_sent)) return;

    if (consumer_count == CONSUMER_QUEUE_LEN) {
        *newest = consumer_usage;
    } else {
        consumer_queue[(consumer_head + consumer_count) % CONSUMER_QUEUE_LEN] = consumer_usage;
        consumer_count++;
    }
}

// A press while the host is suspended asks it to wake up (if it allowed remote wakeup).
static void wake_host_if_suspended(void) {
    if (tud_suspended()) tud_remote_wakeup();
}

static void clear_state_and_queues(void) {
    kbd_modifiers = 0;
    memset(kbd_down, 0, sizeof(kbd_down));
    consumer_usage = 0;
    kbd_count = 0;
    consumer_count = 0;
}

void usb_hid_init(void) {
    tud_init(BOARD_TUD_RHPORT);
}

bool usb_hid_ready(void) {
    return tud_ready();
}

void usb_hid_task(void) {
    tud_task();

    if (bus_reset_pending) {
        bus_reset_pending = false;
        bus_suspend_pending = false;
        clear_state_and_queues();
        memset(&kbd_sent, 0, sizeof(kbd_sent));
        consumer_sent = 0;
    }
    if (bus_suspend_pending) {
        // Drop pending reports and queue an all-released report (if the host saw any key down),
        // which goes out after resume so no key stays held across a host sleep.
        bus_suspend_pending = false;
        clear_state_and_queues();
        queue_kbd_report();
        queue_consumer_report();
    }

    if (!tud_ready()) return;

    if (kbd_count && tud_hid_n_ready(USB_HID_INSTANCE_KEYBOARD)) {
        const hid_keyboard_report_t *report = &kbd_queue[kbd_head];
        if (tud_hid_n_report(USB_HID_INSTANCE_KEYBOARD, 0, report, sizeof(*report))) {
            kbd_sent = *report;
            kbd_head = (kbd_head + 1) % KBD_QUEUE_LEN;
            kbd_count--;
        }
    }
    if (consumer_count && tud_hid_n_ready(USB_HID_INSTANCE_CONSUMER)) {
        uint16_t usage = consumer_queue[consumer_head];
        if (tud_hid_n_report(USB_HID_INSTANCE_CONSUMER, 0, &usage, sizeof(usage))) {
            consumer_sent = usage;
            consumer_head = (consumer_head + 1) % CONSUMER_QUEUE_LEN;
            consumer_count--;
        }
    }
}

bool usb_kbd_key_down(uint8_t usage) {
    if (is_modifier(usage)) {
        kbd_modifiers |= (uint8_t) (1u << (usage - HID_KEY_CONTROL_LEFT));
    } else if (is_key(usage)) {
        kbd_down[usage / 32] |= 1u << (usage % 32);
    } else {
        return false;
    }
    wake_host_if_suspended();
    queue_kbd_report();
    return true;
}

bool usb_kbd_key_up(uint8_t usage) {
    if (is_modifier(usage)) {
        kbd_modifiers &= (uint8_t) ~(1u << (usage - HID_KEY_CONTROL_LEFT));
    } else if (is_key(usage)) {
        kbd_down[usage / 32] &= ~(1u << (usage % 32));
    } else {
        return false;
    }
    queue_kbd_report();
    return true;
}

void usb_kbd_release_all(void) {
    kbd_modifiers = 0;
    memset(kbd_down, 0, sizeof(kbd_down));
    queue_kbd_report();
}

void usb_kbd_set_state(uint8_t modifiers, const uint8_t *keys, uint8_t count) {
    kbd_modifiers = modifiers;
    memset(kbd_down, 0, sizeof(kbd_down));
    for (uint8_t i = 0; i < count; i++) {
        if (is_modifier(keys[i])) {
            kbd_modifiers |= (uint8_t) (1u << (keys[i] - HID_KEY_CONTROL_LEFT));
        } else if (is_key(keys[i])) {
            kbd_down[keys[i] / 32] |= 1u << (keys[i] % 32);
        }
    }
    hid_keyboard_report_t report;
    build_kbd_report(&report);
    if (report.modifier || report.keycode[0]) wake_host_if_suspended();
    queue_kbd_report();
}

uint8_t usb_kbd_leds(void) {
    return host_leds;
}

void usb_consumer_press(uint16_t usage) {
    consumer_usage = usage;
    wake_host_if_suspended();
    queue_consumer_report();
}

void usb_consumer_release(void) {
    consumer_usage = 0;
    queue_consumer_report();
}

void usb_hid_set_vendor_handlers(usb_hid_vendor_set_fn set, usb_hid_vendor_get_fn get) {
    vendor_set = set;
    vendor_get = get;
}

// ---- TinyUSB callbacks: record events only; usb_hid_task() acts on them. ----

void tud_mount_cb(void) {
    bus_reset_pending = true;
}

void tud_umount_cb(void) {
    bus_reset_pending = true;
}

void tud_suspend_cb(bool remote_wakeup_en) {
    (void) remote_wakeup_en;
    bus_suspend_pending = true;
}

uint16_t tud_hid_get_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t report_type,
                               uint8_t *buffer, uint16_t reqlen) {
    (void) report_id;
    if (instance == USB_HID_INSTANCE_VENDOR) {
        if (report_type != HID_REPORT_TYPE_FEATURE || !vendor_get || reqlen < USB_HID_VENDOR_REPORT_LEN) return 0;
        return vendor_get(buffer);
    }
    if (report_type != HID_REPORT_TYPE_INPUT) return 0;
    if (instance == USB_HID_INSTANCE_KEYBOARD && reqlen >= USB_KEYBOARD_REPORT_LEN) {
        memcpy(buffer, &kbd_sent, USB_KEYBOARD_REPORT_LEN);
        return USB_KEYBOARD_REPORT_LEN;
    }
    if (instance == USB_HID_INSTANCE_CONSUMER && reqlen >= USB_CONSUMER_REPORT_LEN) {
        memcpy(buffer, &consumer_sent, USB_CONSUMER_REPORT_LEN);
        return USB_CONSUMER_REPORT_LEN;
    }
    return 0;
}

void tud_hid_set_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t report_type,
                           const uint8_t *buffer, uint16_t bufsize) {
    (void) report_id;
    if (instance == USB_HID_INSTANCE_KEYBOARD && report_type == HID_REPORT_TYPE_OUTPUT && bufsize >= 1) {
        host_leds = buffer[0];
    }
    if (instance == USB_HID_INSTANCE_VENDOR && report_type == HID_REPORT_TYPE_FEATURE && vendor_set) {
        vendor_set(buffer, bufsize);
    }
}
