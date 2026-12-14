#ifndef HID_REPORT_DECODER_H
#define HID_REPORT_DECODER_H

// Decodes HID input reports into hid_event_t using the device's report map, so no report layout
// is assumed. Pure functions: no state, no Bluetooth calls.

#include <stdint.h>

#include "hid_event.h"

// Decode one input report. `report` starts with the report ID when the report map declares IDs.
// Writes a keyboard event if the report has Keyboard page fields and a consumer event if it has
// Consumer page fields (at most two events). Returns the number written; other reports (mouse,
// system control, vendor) give 0.
int hid_report_decode(const uint8_t *report_map, uint16_t report_map_len, const uint8_t *report,
                      uint16_t report_len, hid_event_t events[2]);

// Report ID of the output report carrying keyboard LEDs, 0 if the map uses no report IDs,
// or -1 if the map has no LED output.
int hid_report_led_output_id(const uint8_t *report_map, uint16_t report_map_len);

#endif
