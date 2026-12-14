# BLE keyboard to USB bridge

`ble_usb_bridge` is firmware for a Raspberry Pi Pico 2 W that connects to a Bluetooth LE keyboard
(tested with the Corsair K65 PLUS WIRELESS) and presents it to a PC as a standard USB keyboard plus
a consumer-control (media key) device. Keys, modifiers and volume/mute reach the PC unchanged,
except Right Ctrl + F1–F12, which type stored macros ([macros.md](macros.md)).

## Data path

```
 K65 ──BLE──▶ ble_hid_host ──▶ hid_report_decoder ──▶ hid_event_queue ──▶ key_translator ──▶ macro_engine ──▶ usb_hid ──USB──▶ PC
             (BTstack HOGP)    (report map driven)    (32 events, SPSC)   (state → transitions)  (macro triggers) (TinyUSB)
              └───────────── runs inside cyw43_arch_poll() ─────────────┘ └──────────── bridge_task() / macro_engine_task() / usb_hid_task() ───────────┘

 bridgetool ──USB vendor HID──▶ usb_hid ──▶ config_channel ──┬─▶ macro_config ──▶ macro_store (macros, saved to flash)
                                                            └─▶ bond_transfer ──▶ le_device_db + identity_store (identity cloning)
```

Everything runs in one polling loop in `bridge/main.c`, with no RTOS:

```c
while (true) {
    cyw43_arch_poll();   // BTstack: radio, timers, callbacks; callbacks push events
    bridge_task();       // drain the queue into key_translator; LEDs; console
    macro_engine_task(); // advance macro playback
    macro_store_task();  // save changed macros to flash
    usb_hid_task();      // TinyUSB and USB report queues
}
```

| File | Role | Depends on |
| --- | --- | --- |
| `bridge/ble_hid_host.c` | Scans, connects, pairs, bonds, reconnects; HID service discovery; LED writes | BTstack |
| `bridge/hid_report_decoder.c` | Decodes an input report into keyboard/consumer events using the keyboard's report map | BTstack HID parser only |
| `bridge/hid_event.h`, `hid_event_queue.c` | Event type and bounded lock-free single-producer/single-consumer queue | nothing |
| `bridge/key_translator.c` | Turns state snapshots into key-down/key-up calls to `macro_engine` and consumer press/release calls to `usb_hid` | `macro_engine`, `usb_hid` |
| `bridge/macro_engine.c` | Passes key transitions to `usb_hid`; plays a macro instead of a bound trigger | `macro_store`, `usb_hid` |
| `bridge/macro_store.c` | Macros in RAM, saved to two flash sectors | Pico SDK flash |
| `bridge/config_channel.c` | Routes vendor feature reports to the macro or bond handler | `macro_config`, `bond_transfer`, `usb_hid` |
| `bridge/macro_config.c` | Macro commands on the vendor channel | `macro_store` |
| `bridge/bond_transfer.c` | Bond export/import on the vendor channel ([cloning.md](cloning.md)) | `le_device_db`, `identity_store`, `ble_hid_host` |
| `bridge/identity_store.c` | Persistent override of the dongle's own BLE address | Pico SDK flash |
| `bridge/main.c` | Main loop, overflow handling, LED forwarding, BOOTSEL pairing button, status LED, console | all of the above |
| `bootsel_button/` | Reads BOOTSEL as an input (shared with `usb_hid_test`) | Pico SDK |
| `usb_hid/` | USB HID device, plus a vendor configuration channel since the USB milestone ([usb-hid.md](usb-hid.md)) | TinyUSB only |

BTstack callbacks only decode a report, which is a few dozen operations, and push the result. They
never call TinyUSB or `usb_hid`. `usb_hid` knows nothing about Bluetooth.

## Keyboard connection

- **Pairing a keyboard.** Press **BOOTSEL** on the Pico: this opens a 60-second pairing window and
  the onboard LED blinks. Then put the keyboard in pairing mode (K65: hold Fn + a Bluetooth slot key
  for 3 s). During the window the bridge connects to a device that advertises the HID service with
  the LE General or Limited Discoverable flag. It pairs with LE Legacy Just Works and bonding,
  using the same security settings as the validated `hog_host_demo`. A successful pairing closes
  the window. Outside the window, keyboards in pairing mode are ignored. A keyboard that needs a
  passkey gets it printed on the console.
- **Onboard LED.** Blinking while the pairing window is open, on while a keyboard is connected,
  off otherwise.
- **Reconnecting.** While disconnected the bridge scans continuously and connects to any bonded
  device as soon as it advertises, then re-encrypts with the stored keys. This covers Pico resets
  and power cycles, and the keyboard switching off and on or waking from sleep.
- **Ignoring other devices.** Unbonded devices are left alone unless the pairing window is open and
  they are in pairing mode. A device that fails to connect or set up is ignored for 5 s.
- **Only one keyboard at a time.** The bridge does not scan while connected, so to pair a different
  keyboard, switch the current one off (or forget bonds with `f`) before pressing BOOTSEL.
- **Stale bonds.** If re-encryption fails because the keyboard lost its keys (it was paired
  elsewhere), the bridge deletes its bond. The keyboard can then be paired again with BOOTSEL.
- **Bond storage.** Bonds live in BTstack's flash store in the last two flash sectors, the same
  store `hog_host_demo` uses. The bond made by the demo carried over to the bridge.
- **Timeouts.** A connection attempt that doesn't complete within 5 s is cancelled; security and
  HID discovery must finish within 20 s.

## Translation

- The decoder walks each report with BTstack's HID parser and the keyboard's own report map, so it
  assumes no byte layout. Keyboard page fields become a keyboard snapshot (modifier byte plus up to
  six keys). Consumer page fields become a consumer snapshot (one usage). Reports with neither,
  such as the K65's mouse (IDs 2, 3) and system control (ID 5) reports, are ignored.
- The translator compares each snapshot with the previous one and calls `usb_kbd_key_up()` for
  released keys and modifiers, then `usb_kbd_key_down()` for pressed ones. A modifier and a key
  pressed in the same report therefore reach the PC as modifier first, and the reverse on release.
  Identical consecutive reports produce nothing.
- ErrorRollOver from the keyboard (too many keys) keeps the previous keys held, the same thing a
  USB host does. The USB side reports at most six keys.
- Consumer control: a new usage releases the previous one first, so every usage gets its own press
  and release. All consumer usages are passed through. The K65 sends Volume Increment (`0xE9`),
  Volume Decrement (`0xEA`) and Mute (`0xE2`).

## Avoiding stuck keys

| Event | Handling |
| --- | --- |
| Keyboard disconnects (switched off, out of range, link lost) | `ble_hid_host` queues a disconnect event; the translator releases every key and the consumer usage |
| Event queue overflows | The flag is latched, queued events are discarded and everything is released. The keyboard's next report re-presses keys that are still held. |
| USB unplugged, Pico reset or power cycled | The PC drops the device and releases its keys; `usb_hid` starts released |
| USB host resets, re-configures or suspends | `usb_hid` clears its state (see [usb-hid.md](usb-hid.md)) |

A key held while the keyboard loses power stays down on the PC until the BLE supervision timeout
(2.16 s for the K65) declares the link lost, and the PC auto-repeats it in that time. The bridge
cannot detect the loss sooner.

## Keyboard LEDs

The bridge forwards the PC's LED state (Num, Caps, Scroll Lock) to the keyboard. It finds the LED
output report in the report map (ID 1 on the K65) and writes it whenever the PC's state changes,
plus once after each connection.

## Build and flash

```bash
cd $HOME/bt-dongle
export PICO_SDK_PATH=$HOME/pico/pico-sdk-2.3.1
export PICO_TOOLCHAIN_PATH=$HOME/pico/arm-gnu-toolchain-14.2.rel1-x86_64-arm-none-eabi
cmake -S . -B build -Dpicotool_DIR=$HOME/pico/picotool-2.3.1/picotool
make -C build -j$(nproc) ble_usb_bridge

$HOME/pico/openocd-0.12.0+dev/openocd -s $HOME/pico/openocd-0.12.0+dev/scripts \
  -f interface/cmsis-dap.cfg -f target/rp2350.cfg -c "adapter speed 5000" \
  -c "program build/bridge/ble_usb_bridge.elf verify reset exit"
```

Or copy `build/bridge/ble_usb_bridge.uf2` to the Pico in BOOTSEL mode. Flashing over SWD or UF2
keeps the bonds and macros, which live in the last flash sectors ([macros.md](macros.md#storage)). Size: 424 KB flash (mostly CYW43 firmware), 25 KB RAM.

`cmake -DBRIDGE_HCI_DUMP=ON` streams every HCI packet to the console for debugging. Turn it off
for normal use: the UART output slows the main loop.

## Console

UART0 on GP0/GP1 at 115200 baud (the Debugprobe's `/dev/ttyACM0`). It prints connection events
and accepts:

| Key | Action |
| --- | --- |
| `p` | Open the pairing window, the same as pressing BOOTSEL |
| `s` | Status: the dongle's own BLE address, BLE state and peer, bonds, pairing window, USB state, host LEDs, queue overflows |
| `f` | Forget all bonds and disconnect (pairing again still needs the pairing window) |
| `r` | Toggle a log of every raw input report from the keyboard |
| `m` then `1`–`9`, `0`, `-`, `=` | Play macro 1–12 |
| `?` | Help |

Typical output when a bonded keyboard reconnects:

```
ble: up, 2 bonded device(s), scanning
ble: found bonded keyboard C7:82:03:4B:12:FB, connecting
ble: re-encrypted with stored bond
ble: keyboard ready (1 HID service(s), LED output report 1)
```

## Testing on Linux

`tools/usb_hid_capture.py` (see [usb-hid.md](usb-hid.md)) grabs the bridge's USB input devices so
typing doesn't reach the desktop, and prints every key event and raw report. It ends with the
reconstructed text and any key still down:

```bash
tools/usb_hid_capture.py --seconds 120          # then type on the keyboard
tools/usb_hid_capture.py --led caps --seconds 2 # PC → bridge → keyboard LED write; see the console
```

## Test results (11 Dec 2026, Linux, Corsair K65 PLUS on BLE slot 1)

| Check | Result |
| --- | --- |
| Clean build | Pass: no warnings with `-Wall -Wextra` on project files |
| USB enumeration | Pass: `046D:C31C`, keyboard + consumer control, as in the USB milestone |
| Reconnection with existing bond | Pass: the bond made by `hog_host_demo` was used without re-pairing |
| Text | Pass: `The quick brown fox 123!` + Enter, `back` + Enter |
| Modifiers | Pass: Shift for capitals and `!`; Ctrl+Shift+A sent as Shift, Ctrl, A down / A up / modifiers up |
| Simultaneous keys | Pass: A S D F held together arrived as one report `04 07 09 16` |
| Rapid keys | Pass: 14 fast `j` presses, 14 releases, press lengths in steps of the 11.25 ms connection interval |
| Volume knob | Pass: up ×2, down ×2, mute ×2, each a press then a release on the consumer interface |
| Keyboard off with X held | Pass: link lost (reason 0x08), bridge released X, reconnected automatically after the keyboard came back on |
| Pico reset | Pass: re-encrypted 2.5 s after reset, typing-ready after 5.6 s, without user action |
| Stuck keys | Pass: none at the end of any capture |
| LED pass-through | Pass: Caps Lock on/off from the PC is written to report ID 1 and the K65's Caps Lock LED follows it, in step with the PC's other keyboards |
| Pairing window | Pass: K65 slot 2 in pairing mode was ignored until BOOTSEL was pressed, then paired at once and the window closed; switching back to slot 1 reconnected from its bond without BOOTSEL; the window also closes by itself after 60 s |
| Decoder, translator, queue (PC test with the K65 report map and captured reports) | Pass: ordering, repeats, rollover, consumer switching, ignored mouse/system reports, disconnect, overflow |

## Limitations

- During the 60-second pairing window, the first HID device in pairing mode within range is paired.
- Reconnection matches the bonded address. Keyboards that advertise with resolvable private
  addresses (the K65 uses a static address) reconnect only when in pairing mode.
- HID discovery runs on every connection (about 3 s, mostly reading the 216-byte report map at the
  K65's 23-byte ATT MTU). Caching it would make reconnection faster.
- The decoder reads array fields as raw usage codes, which is right when the usage minimum is 0
  (true for the K65 and typical keyboards).
- Not tested on hardware: event queue overflow (one keyboard cannot fill it; covered by the PC
  test), stale-bond deletion, USB suspend/remote wakeup.
- The main loop busy-polls, so the Pico never sleeps; it is powered from USB.
