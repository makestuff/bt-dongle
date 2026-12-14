// Macro half of the vendor configuration channel. config_channel.c routes the macro SET commands
// here and asks this module to fill a macro GET response. Protocol: docs/macros.md.
//
// SET header: [0] command, [1] slot, [2] offset or length, [3] count, [8..63] keystrokes.
// GET body (after the common version/status/stream header):
//   [3] slot  [4] offset  [5] length  [6] slot count  [7] maximum length  [8..63] keystrokes.

#include "macro_config.h"

#include <string.h>

#include "config_protocol.h"
#include "macro_store.h"

static uint8_t staging[MACRO_MAX_LEN];
static uint8_t selected_slot, selected_offset;
static bool bad_command;

bool macro_config_set(const uint8_t *r, uint16_t len) {
    if (len < CFG_HEADER_LEN) return false;
    uint8_t slot = r[1], arg = r[2], count = r[3];
    bool ok;
    switch (r[0]) {
    case CFG_MACRO_WRITE:
        ok = count <= CFG_CHUNK_LEN && arg + count <= MACRO_MAX_LEN;
        if (ok) memcpy(staging + arg, r + CFG_HEADER_LEN, count);
        break;
    case CFG_MACRO_COMMIT:
        ok = macro_store_set(slot, staging, arg);
        break;
    case CFG_MACRO_SELECT:
        ok = slot < MACRO_SLOTS;
        if (ok) {
            selected_slot = slot;
            selected_offset = arg;
        }
        break;
    default:
        return false; // not a macro command
    }
    bad_command = !ok;
    return true;
}

void macro_config_get(uint8_t *r) {
    const uint8_t *strokes;
    uint8_t len = macro_store_get(selected_slot, &strokes);

    r[1] = macro_store_failed() ? CFG_STATUS_FLASH_FAILED
         : bad_command          ? CFG_STATUS_BAD_COMMAND
         : macro_store_saving() ? CFG_STATUS_SAVING
                                : CFG_STATUS_OK;
    r[2] = CFG_STREAM_MACRO;
    r[3] = selected_slot;
    r[4] = selected_offset;
    r[5] = len;
    r[6] = MACRO_SLOTS;
    r[7] = MACRO_MAX_LEN;
    if (selected_offset < len) {
        unsigned n = len - selected_offset;
        memcpy(r + CFG_HEADER_LEN, strokes + selected_offset, n < CFG_CHUNK_LEN ? n : CFG_CHUNK_LEN);
    }
}
