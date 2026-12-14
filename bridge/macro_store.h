#ifndef MACRO_STORE_H
#define MACRO_STORE_H

// Persistent macro storage: MACRO_SLOTS macros of up to MACRO_MAX_LEN keystrokes each, kept in
// RAM and saved to two dedicated flash sectors just below BTstack's bond storage.
//
// A keystroke is one byte: bits 0-6 are a Keyboard page usage (0x04-0x7F), bit 7 adds Left
// Shift. Characters are turned into keystrokes on the PC (tools/macrotool), which knows the
// PC's keyboard layout.
//
// Call everything from the main loop.

#include <stdbool.h>
#include <stdint.h>

#define MACRO_SLOTS 12
#define MACRO_MAX_LEN 255
#define MACRO_STROKE_SHIFT 0x80
#define MACRO_STROKE_USAGE_MASK 0x7f

// Load the saved macros (all empty if flash holds none).
void macro_store_init(void);

// Returns the length of `slot`'s macro (0 = unbound) and points *strokes at its keystrokes.
uint8_t macro_store_get(unsigned slot, const uint8_t **strokes);

// Replace `slot`'s macro in RAM and schedule a save. False if the slot, length or a keystroke
// is invalid (nothing changes then).
bool macro_store_set(unsigned slot, const uint8_t *strokes, uint8_t len);

// True while a change has not yet been written to flash.
bool macro_store_saving(void);

// True if the last flash write failed verification.
bool macro_store_failed(void);

// Write pending changes to flash. Interrupts are off for the erase and program (tens of ms).
void macro_store_task(void);

#endif
