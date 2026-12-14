#ifndef MACRO_ENGINE_H
#define MACRO_ENGINE_H

// Macro engine: sits between the key translator and usb_hid. Keyboard key transitions pass
// through to USB unchanged, except Right Ctrl + F1..F12 with a macro bound to that slot: the
// F-key is swallowed and the macro is typed instead.
//
// While a macro plays it owns the USB keyboard: physical keys are tracked but not forwarded,
// and other triggers are ignored. Afterwards USB is set to the keys still physically held.

#include <stdbool.h>
#include <stdint.h>

// Physical key transitions from the translator (Keyboard page usages, modifiers 0xE0-0xE7).
void macro_engine_key_down(uint8_t usage);
void macro_engine_key_up(uint8_t usage);

// Stop any playback, forget the physical state and release every USB key.
void macro_engine_reset(void);

// Play `slot`'s macro (0-11) as if its trigger had been pressed. False if it cannot start.
bool macro_engine_play(unsigned slot);

// Advance playback. Call on every main-loop iteration.
void macro_engine_task(void);

#endif
