#ifndef CONFIG_PROTOCOL_H
#define CONFIG_PROTOCOL_H

// Shared layout of the 64-byte vendor feature report that bridgetool and the bridge exchange over
// USB (see docs/macros.md and docs/cloning.md). Every report has an 8-byte header; GET_REPORT
// responses also start with version, status and stream bytes.

#define CFG_PROTOCOL_VERSION 2
#define CFG_HEADER_LEN 8
#define CFG_REPORT_LEN 64 // == USB_HID_VENDOR_REPORT_LEN
#define CFG_CHUNK_LEN (CFG_REPORT_LEN - CFG_HEADER_LEN)

// SET_REPORT command, in byte 0. Each command's other header bytes are noted by the module that
// handles it (macro_config.c, bond_transfer.c).
enum {
    CFG_MACRO_WRITE = 0x01,
    CFG_MACRO_COMMIT = 0x02,
    CFG_MACRO_SELECT = 0x03,
    CFG_BOND_EXPORT = 0x10,        // [2,3] read offset (LE); offset 0 rebuilds the snapshot
    CFG_BOND_IMPORT_BEGIN = 0x20,  // clear the import staging buffer
    CFG_BOND_IMPORT_WRITE = 0x21,  // [2,3] offset (LE), [4] count, [8..] bytes
    CFG_BOND_IMPORT_COMMIT = 0x22, // [2,3] total length (LE)
};

// GET_REPORT byte 2: which stream the response describes.
enum {
    CFG_STREAM_MACRO = 0,
    CFG_STREAM_BOND = 1,
};

// GET_REPORT byte 1: status.
enum {
    CFG_STATUS_OK = 0,
    CFG_STATUS_SAVING = 1,       // a change is still being written to flash
    CFG_STATUS_BAD_COMMAND = 2,  // the last command was rejected
    CFG_STATUS_FLASH_FAILED = 3, // a flash write failed; storage is unusable
    CFG_STATUS_REBOOTING = 4,    // an import is applied; the device is about to reboot
};

#endif
