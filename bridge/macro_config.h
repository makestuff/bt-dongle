#ifndef MACRO_CONFIG_H
#define MACRO_CONFIG_H

// Macro half of the vendor configuration channel (config_channel.c). Protocol: docs/macros.md.

#include <stdbool.h>
#include <stdint.h>

// Handle a macro SET command. Returns false if `r` is not a macro command (so the dispatcher can
// try another handler); true if it was handled, whether or not it was valid.
bool macro_config_set(const uint8_t *r, uint16_t len);

// Fill a macro GET response (64 bytes). The caller has set byte 0 to the protocol version.
void macro_config_get(uint8_t *r);

#endif
