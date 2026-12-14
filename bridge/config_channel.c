#include "config_channel.h"

#include <string.h>

#include "bond_transfer.h"
#include "config_protocol.h"
#include "macro_config.h"
#include "usb_hid.h"

// Which stream the next GET_REPORT describes. A SET command that one handler claims makes that
// handler's stream current, so a read after it returns the matching response.
static uint8_t active_stream = CFG_STREAM_MACRO;

static void on_set(const uint8_t *data, uint16_t len) {
    if (macro_config_set(data, len)) {
        active_stream = CFG_STREAM_MACRO;
    } else if (bond_transfer_set(data, len)) {
        active_stream = CFG_STREAM_BOND;
    }
}

static uint16_t on_get(uint8_t *data) {
    memset(data, 0, CFG_REPORT_LEN);
    data[0] = CFG_PROTOCOL_VERSION;
    if (active_stream == CFG_STREAM_BOND) {
        bond_transfer_get(data);
    } else {
        macro_config_get(data);
    }
    return CFG_REPORT_LEN;
}

void config_channel_init(void) {
    usb_hid_set_vendor_handlers(on_set, on_get);
}
