#ifndef BOND_TRANSFER_H
#define BOND_TRANSFER_H

// Bond half of the vendor configuration channel (config_channel.c): exports this dongle's BLE
// identity (its own address and the stored bonds) to the PC, and imports one onto a fresh dongle,
// so two Picos share one identity (see docs/cloning.md). Protocol: docs/cloning.md.

#include <stdbool.h>
#include <stdint.h>

// Handle a bond SET command. Returns false if `r` is not a bond command; true if it was handled.
bool bond_transfer_set(const uint8_t *r, uint16_t len);

// Fill a bond GET response (64 bytes). The caller has set byte 0 to the protocol version.
void bond_transfer_get(uint8_t *r);

// Apply a committed import and reboot. Call on every main-loop iteration.
void bond_transfer_task(void);

#endif
