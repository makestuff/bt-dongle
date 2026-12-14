#include "hid_report_decoder.h"

#include <stdbool.h>
#include <string.h>

#include "btstack_hid_parser.h"

#define USAGE_PAGE_KEYBOARD 0x07
#define USAGE_PAGE_LED 0x08
#define USAGE_PAGE_CONSUMER 0x0C
#define KEY_ERROR_UNDEFINED 0x03 // usages 0x01-0x03: ErrorRollOver, POSTFail, ErrorUndefined
#define KEY_MODIFIER_FIRST 0xE0
#define KEY_MODIFIER_LAST 0xE7

int hid_report_decode(const uint8_t *report_map, uint16_t report_map_len, const uint8_t *report,
                      uint16_t report_len, hid_event_t events[2]) {
    hid_event_t keyboard = { .type = HID_EVENT_KEYBOARD };
    hid_event_t consumer = { .type = HID_EVENT_CONSUMER };
    bool has_keyboard = false, has_consumer = false;
    unsigned key_count = 0;

    btstack_hid_parser_t parser;
    btstack_hid_parser_init(&parser, report_map, report_map_len, HID_REPORT_TYPE_INPUT, report, report_len);
    while (btstack_hid_parser_has_more(&parser)) {
        uint16_t usage_page, usage;
        int32_t value;
        btstack_hid_parser_get_field(&parser, &usage_page, &usage, &value);

        // Array fields come back as usage = the reported code, value = 1 (usage 0 = empty slot);
        // variable fields as usage = the field's usage, value = its state.
        if (usage_page == USAGE_PAGE_KEYBOARD) {
            has_keyboard = true;
            if (value == 0 || usage == 0) continue;
            if (usage >= KEY_MODIFIER_FIRST && usage <= KEY_MODIFIER_LAST) {
                keyboard.keyboard.modifiers |= (uint8_t) (1u << (usage - KEY_MODIFIER_FIRST));
            } else if (usage <= KEY_ERROR_UNDEFINED || key_count == HID_EVENT_MAX_KEYS) {
                keyboard.keyboard.rollover = true;
            } else {
                keyboard.keyboard.keys[key_count++] = (uint8_t) usage;
            }
        } else if (usage_page == USAGE_PAGE_CONSUMER) {
            has_consumer = true;
            if (value != 0 && usage != 0 && consumer.consumer.usage == 0) consumer.consumer.usage = usage;
        }
    }

    int count = 0;
    if (has_keyboard) {
        if (keyboard.keyboard.rollover) memset(keyboard.keyboard.keys, 0, sizeof(keyboard.keyboard.keys));
        events[count++] = keyboard;
    }
    if (has_consumer) events[count++] = consumer;
    return count;
}

int hid_report_led_output_id(const uint8_t *report_map, uint16_t report_map_len) {
    btstack_hid_usage_iterator_t iterator;
    btstack_hid_usage_iterator_init(&iterator, report_map, report_map_len, HID_REPORT_TYPE_OUTPUT);
    while (btstack_hid_usage_iterator_has_more(&iterator)) {
        btstack_hid_usage_item_t item;
        btstack_hid_usage_iterator_get_item(&iterator, &item);
        if (item.usage_page == USAGE_PAGE_LED) {
            return item.report_id == HID_REPORT_ID_UNDEFINED ? 0 : item.report_id;
        }
    }
    return -1;
}
