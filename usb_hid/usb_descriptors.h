#ifndef USB_DESCRIPTORS_H
#define USB_DESCRIPTORS_H

// Private to the usb_hid library: HID instance numbers follow the interface order in the
// configuration descriptor, so instance N is interface N.
enum {
    USB_HID_INSTANCE_KEYBOARD = 0,
    USB_HID_INSTANCE_CONSUMER = 1,
    USB_HID_INSTANCE_VENDOR = 2,
};

#define USB_KEYBOARD_REPORT_LEN 8
#define USB_CONSUMER_REPORT_LEN 2

#endif
