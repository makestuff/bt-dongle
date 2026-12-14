#ifndef KEY_TRANSLATOR_H
#define KEY_TRANSLATOR_H

// Translation layer: turns hid_event_t state snapshots into key-down/key-up transitions. Keyboard
// transitions go to the macro engine (which forwards them to usb_hid); consumer-control usages
// go straight to usb_hid.

#include "hid_event.h"

void key_translator_handle(const hid_event_t *event);

// Release everything on USB (stopping any macro) and forget the source state.
void key_translator_reset(void);

#endif
