#ifndef CONFIG_CHANNEL_H
#define CONFIG_CHANNEL_H

// Registers the usb_hid vendor feature-report handlers and routes each command to the macro or
// bond handler. bridgetool on the PC drives it. See docs/macros.md and docs/cloning.md.

void config_channel_init(void);

#endif
