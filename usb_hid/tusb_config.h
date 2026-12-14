#ifndef TUSB_CONFIG_H
#define TUSB_CONFIG_H

// TinyUSB configuration for the usb_hid library: device mode only, two HID interfaces.

#ifndef BOARD_TUD_RHPORT
#define BOARD_TUD_RHPORT 0
#endif

#ifndef CFG_TUSB_MCU
#error CFG_TUSB_MCU must be defined
#endif

#ifndef CFG_TUSB_OS
#define CFG_TUSB_OS OPT_OS_NONE
#endif

#ifndef CFG_TUSB_DEBUG
#define CFG_TUSB_DEBUG 0
#endif

#define CFG_TUD_ENABLED        1
#define CFG_TUD_MAX_SPEED      OPT_MODE_DEFAULT_SPEED
#define CFG_TUD_ENDPOINT0_SIZE 64

#ifndef CFG_TUSB_MEM_SECTION
#define CFG_TUSB_MEM_SECTION
#endif
#ifndef CFG_TUSB_MEM_ALIGN
#define CFG_TUSB_MEM_ALIGN __attribute__((aligned(4)))
#endif

// Interface 0: boot keyboard. Interface 1: consumer control. Interface 2: vendor configuration.
#define CFG_TUD_HID            3
#define CFG_TUD_CDC            0
#define CFG_TUD_MSC            0
#define CFG_TUD_MIDI           0
#define CFG_TUD_VENDOR         0

// Sizes TinyUSB's per-interface endpoint and control buffers, so it must hold the largest report:
// the 64-byte vendor feature report (no report IDs are used). The endpoints themselves are
// declared with their own, smaller packet sizes in usb_descriptors.c.
#define CFG_TUD_HID_EP_BUFSIZE 64

#endif
