#ifndef BOOTSEL_BUTTON_H
#define BOOTSEL_BUTTON_H

#include <stdbool.h>

// True while the BOOTSEL button is held. BOOTSEL shares the flash chip-select line, so this
// briefly disables flash access with interrupts off (a few microseconds). Single-core use only.
bool bootsel_button_pressed(void);

#endif
