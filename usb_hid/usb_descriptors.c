// USB descriptors for the usb_hid library. See docs/usb-hid.md for the full layout.

#include <string.h>

#include "pico/unique_id.h"
#include "tusb.h"
#include "usb_descriptors.h"
#include "usb_hid.h"

// Logitech K120 keyboard identity (VID 0x046D, PID 0xC31C): the dongle presents itself as a
// generic Logitech USB keyboard. This is a real vendor's ID, used deliberately so hosts treat the
// dongle as an ordinary keyboard; it is not an identity to distribute under.
#define USB_VID 0x046D
#define USB_PID 0xC31C
// Bump whenever a descriptor changes, so Windows does not reuse its cached copy.
#define USB_BCD_DEVICE 0x0102

enum {
    STRID_LANGID = 0,
    STRID_MANUFACTURER,
    STRID_PRODUCT,
    STRID_SERIAL,
    STRID_ITF_KEYBOARD,
    STRID_ITF_CONSUMER,
    STRID_ITF_VENDOR,
};

enum {
    ITF_NUM_KEYBOARD = USB_HID_INSTANCE_KEYBOARD,
    ITF_NUM_CONSUMER = USB_HID_INSTANCE_CONSUMER,
    ITF_NUM_VENDOR = USB_HID_INSTANCE_VENDOR,
    ITF_NUM_TOTAL,
};

#define EPNUM_KEYBOARD 0x81
#define EPNUM_CONSUMER 0x82
#define EPNUM_VENDOR 0x83

static const tusb_desc_device_t desc_device = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bDeviceClass = 0x00, // class is defined per interface
    .bDeviceSubClass = 0x00,
    .bDeviceProtocol = 0x00,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = USB_VID,
    .idProduct = USB_PID,
    .bcdDevice = USB_BCD_DEVICE,
    .iManufacturer = STRID_MANUFACTURER,
    .iProduct = STRID_PRODUCT,
    .iSerialNumber = STRID_SERIAL,
    .bNumConfigurations = 1,
};

const uint8_t *tud_descriptor_device_cb(void) {
    return (const uint8_t *) &desc_device;
}

// Boot-compatible keyboard: modifiers, reserved byte, 6 key codes; LED output report. No report ID.
static const uint8_t desc_hid_report_keyboard[] = {
    TUD_HID_REPORT_DESC_KEYBOARD()
};

// Consumer control: one 16-bit usage (0x000-0x3FF). No report ID.
static const uint8_t desc_hid_report_consumer[] = {
    TUD_HID_REPORT_DESC_CONSUMER()
};

// Vendor configuration channel: one 64-byte feature report (Vendor page 0xFF00, usage 1). No
// input or output reports, so operating systems leave it to applications (hidraw on Linux).
static const uint8_t desc_hid_report_vendor[] = {
    HID_USAGE_PAGE_N(HID_USAGE_PAGE_VENDOR, 2),
    HID_USAGE(0x01),
    HID_COLLECTION(HID_COLLECTION_APPLICATION),
        HID_USAGE(0x02),
        HID_LOGICAL_MIN(0x00),
        HID_LOGICAL_MAX_N(0xff, 2),
        HID_REPORT_SIZE(8),
        HID_REPORT_COUNT(USB_HID_VENDOR_REPORT_LEN),
        HID_FEATURE(HID_DATA | HID_VARIABLE | HID_ABSOLUTE),
    HID_COLLECTION_END,
};

const uint8_t *tud_hid_descriptor_report_cb(uint8_t instance) {
    switch (instance) {
    case USB_HID_INSTANCE_KEYBOARD: return desc_hid_report_keyboard;
    case USB_HID_INSTANCE_CONSUMER: return desc_hid_report_consumer;
    default: return desc_hid_report_vendor;
    }
}

#define CONFIG_TOTAL_LEN (TUD_CONFIG_DESC_LEN + 3 * TUD_HID_DESC_LEN)

static const uint8_t desc_configuration[] = {
    TUD_CONFIG_DESCRIPTOR(1, ITF_NUM_TOTAL, 0, CONFIG_TOTAL_LEN, TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP, 100),
    // Keyboard: boot subclass, keyboard protocol, polled every 1 ms.
    TUD_HID_DESCRIPTOR(ITF_NUM_KEYBOARD, STRID_ITF_KEYBOARD, HID_ITF_PROTOCOL_KEYBOARD,
                       sizeof(desc_hid_report_keyboard), EPNUM_KEYBOARD, 8, 1),
    // Consumer control: no boot subclass, polled every 10 ms.
    TUD_HID_DESCRIPTOR(ITF_NUM_CONSUMER, STRID_ITF_CONSUMER, HID_ITF_PROTOCOL_NONE,
                       sizeof(desc_hid_report_consumer), EPNUM_CONSUMER, 8, 10),
    // Vendor configuration: HID requires an interrupt IN endpoint, but nothing is ever sent on it.
    TUD_HID_DESCRIPTOR(ITF_NUM_VENDOR, STRID_ITF_VENDOR, HID_ITF_PROTOCOL_NONE,
                       sizeof(desc_hid_report_vendor), EPNUM_VENDOR, 8, 100),
};

const uint8_t *tud_descriptor_configuration_cb(uint8_t index) {
    (void) index;
    return desc_configuration;
}

static const char *const string_desc[] = {
    [STRID_MANUFACTURER] = "MakeStuff",
    [STRID_PRODUCT] = "Bluetooth Keyboard Dongle",
    [STRID_SERIAL] = NULL, // filled from the flash chip's unique ID
    [STRID_ITF_KEYBOARD] = "Keyboard",
    [STRID_ITF_CONSUMER] = "Consumer Control",
    [STRID_ITF_VENDOR] = "Configuration",
};

static uint16_t desc_str[32 + 1];

const uint16_t *tud_descriptor_string_cb(uint8_t index, uint16_t langid) {
    (void) langid;
    char serial[2 * PICO_UNIQUE_BOARD_ID_SIZE_BYTES + 1];
    const char *str;
    size_t len;

    if (index == STRID_LANGID) {
        desc_str[1] = 0x0409; // English (US)
        len = 1;
    } else {
        if (index >= TU_ARRAY_SIZE(string_desc)) return NULL;
        if (index == STRID_SERIAL) {
            pico_get_unique_board_id_string(serial, sizeof(serial));
            str = serial;
        } else {
            str = string_desc[index];
        }
        len = strlen(str);
        if (len > 32) len = 32;
        for (size_t i = 0; i < len; i++) desc_str[1 + i] = (uint8_t) str[i];
    }
    desc_str[0] = (uint16_t) ((TUSB_DESC_STRING << 8) | (2 * len + 2));
    return desc_str;
}
