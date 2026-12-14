#ifndef IDENTITY_STORE_H
#define IDENTITY_STORE_H

// Persistent override of the dongle's own Bluetooth address, used to clone one Pico's BLE
// identity onto another (see docs/cloning.md). The CYW43 radio derives a unique address from its
// Wi-Fi MAC; this store holds an address to use instead, applied before the radio powers on.
//
// Call everything from the main loop.

#include <stdbool.h>
#include <stdint.h>

#include "bluetooth.h" // bd_addr_t

// Load the override from flash (none if flash holds none).
void identity_store_init(void);

// If an override address is set, copy it to `addr` and return true.
bool identity_store_get(bd_addr_t addr);

// Set (non-NULL) or clear (NULL) the override and schedule a save.
void identity_store_set(const bd_addr_t addr);

// True while a change has not yet been written to flash.
bool identity_store_saving(void);

// Write a pending change to flash. Interrupts are off for the erase and program.
void identity_store_task(void);

#endif
