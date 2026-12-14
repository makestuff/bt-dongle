# USB HID keyboard (Pico 2 W)

`usb_hid` turns a Raspberry Pi Pico 2 W (RP2350) into a standard USB keyboard with a separate
consumer-control (media key) interface, using the TinyUSB device stack in pico-sdk 2.3.1. It needs no
drivers on Linux or Windows. `usb_hid_test` is a firmware image that drives it through a scripted test
sequence. Bluetooth is not involved yet.

## Architecture

```
              this milestone                                   next milestone
┌──────────────────────────────┐            ┌─────────────────────────────────────────────┐
│ usb_hid_test/                │            │ BLE HID input → translation → macro engine  │
│   test_harness.c (scripted)  │            └──────────────────────┬──────────────────────┘
└──────────────┬───────────────┘                                   │ same API
               ▼                                                   ▼
┌──────────────────────────────────────────────────────────────────────────────────────────┐
│ usb_hid/  usb_hid.h API → logical key state → report queues → usb_hid_task() → TinyUSB │
└──────────────────────────────────────────────────────────────────────────────────────────┘
```

- `usb_hid/` depends only on TinyUSB and `pico_unique_id`. It knows nothing about Bluetooth or the test.
- TinyUSB callbacks only record bus events or copy data; `usb_hid_task()` acts on them.
- Everything runs in one main loop. Each subsystem gets a non-blocking `*_task()` call:

  ```c
  usb_hid_init();
  while (true) {
      usb_hid_task();
      test_harness_task();   // later: BTstack polling and the BLE event queue
  }
  ```
- Every API call must come from that main-loop context. A producer elsewhere, such as an interrupt
  handler, must pass events through a queue that the main loop drains.

| File | Role |
| --- | --- |
| `usb_hid/usb_hid.h`, `usb_hid.c` | Public API, key state, report queues, TinyUSB HID callbacks |
| `usb_hid/usb_descriptors.c` | Device, configuration, HID report and string descriptors |
| `usb_hid/tusb_config.h` | TinyUSB configuration: device mode, 3 HID interfaces |
| `usb_hid_test/test_harness.c` | Scripted sequence; uses only the public API |
| `usb_hid_test/main.c` | Main loop |
| `tools/usb_hid_capture.py` | Linux host tool: captures the device's events without them reaching the desktop |

Removing the test harness means deleting `test_harness.c`/`.h` and its two calls in `main.c`.

## Build

You need pico-sdk 2.3.1 (with the TinyUSB submodule), the Arm GNU toolchain, and picotool. On this
machine they live in `~/pico`, kept apart from the VS Code extension's `~/.pico-sdk` (which holds
SDK 2.1.0):

| Path | Contents |
| --- | --- |
| `~/pico/pico-sdk-2.3.1` | pico-sdk 2.3.1 with BTstack v1.8.2, TinyUSB, cyw43-driver and lwIP submodules |
| `~/pico/arm-gnu-toolchain-14.2.rel1-x86_64-arm-none-eabi` | Arm GNU Toolchain 14.2.Rel1 |
| `~/pico/openocd-0.12.0+dev` | Raspberry Pi's OpenOCD build (RP2040 and RP2350 support) |
| `~/pico/picotool-2.3.1` | picotool 2.3.1 |

```bash
cd /var/chris/pico-fun
export PICO_SDK_PATH=~/pico/pico-sdk-2.3.1
export PICO_TOOLCHAIN_PATH=~/pico/arm-gnu-toolchain-14.2.rel1-x86_64-arm-none-eabi
cmake -S . -B build -Dpicotool_DIR=$HOME/pico/picotool-2.3.1/picotool
make -C build -j$(nproc) usb_hid_test
```

The SDK checkout carries one local change: `lib/btstack/example/hog_host_demo.c` calls
`sm_set_secure_connections_only_mode(false)`, so the BLE demo can pair with the K65. It does not
affect this project.

`PICO_BOARD` defaults to `pico2_w` in the top-level `CMakeLists.txt`. The outputs are
`build/usb_hid_test/usb_hid_test.elf` and `usb_hid_test.uf2`.

## Flash

Over SWD with the Debugprobe (note `target/rp2350.cfg`; `rp2040.cfg` cannot connect to a Pico 2 W):

```bash
~/pico/openocd-0.12.0+dev/openocd -s ~/pico/openocd-0.12.0+dev/scripts \
  -f interface/cmsis-dap.cfg -f target/rp2350.cfg -c "adapter speed 5000" \
  -c "program build/usb_hid_test/usb_hid_test.elf verify reset exit"
```

Or hold BOOTSEL while plugging in the Pico, then copy `usb_hid_test.uf2` onto the `RP2350` drive.

The UART console is UART0 on GP0/GP1 at 115200 baud: the Debugprobe's serial port, `/dev/ttyACM0` on this PC.

## USB identity

| Field | Value |
| --- | --- |
| VID:PID | `046D:C31C`, a Logitech K120 keyboard; the dongle presents itself as a generic Logitech keyboard |
| bcdDevice | `0x0101` (`0x0100` before the vendor interface was added); bump it whenever a descriptor changes, because Windows caches descriptors per VID/PID/bcdDevice |
| Manufacturer | `pico-fun` |
| Product | `Pico 2 W HID Keyboard` |
| Serial number | The flash chip's 64-bit unique ID in hex, such as `7C16518DD1FAB69B` |

`046D:C31C` is Logitech's own VID with the K120 keyboard's PID, used deliberately so a host treats
the dongle as an ordinary Logitech keyboard. It is a real vendor's identifier, not one to ship a
different product under. (Earlier builds used the pid.codes test ID `1209:0001`.)

## Descriptors and interfaces

USB 2.0 full speed, one configuration: bus powered, 100 mA, remote wakeup supported.

| Interface | Class / subclass / protocol | Endpoint | Poll interval | Report descriptor | Interface string |
| --- | --- | --- | --- | --- | --- |
| 0 | HID / Boot (1) / Keyboard (1) | `0x81` IN, 8 bytes | 1 ms | 65 bytes | `Keyboard` |
| 1 | HID / none (0) / none (0) | `0x82` IN, 8 bytes | 10 ms | 23 bytes | `Consumer Control` |
| 2 | HID / none (0) / none (0) | `0x83` IN, 8 bytes, never used | 100 ms | 21 bytes | `Configuration` |

No interface uses report IDs. The keyboard has no OUT endpoint: the host sets LEDs with a
`SET_REPORT` (Output) control request.

### Keyboard report (interface 0)

Report descriptor: `05 01 09 06 a1 01 05 07 19 e0 29 e7 15 00 25 01 95 08 75 01 81 02 95 01 75 08 81 01 05 08 19 01 29 05 95 05 75 01 91 02 95 01 75 03 91 01 05 07 19 00 2a ff 00 15 00 26 ff 00 95 06 75 08 81 00 c0`

Input, 8 bytes, the HID boot keyboard layout, identical in boot and report protocol:

| Byte | Content |
| --- | --- |
| 0 | Modifiers: bit 0 LCtrl, 1 LShift, 2 LAlt, 3 LGUI, 4 RCtrl, 5 RShift, 6 RAlt, 7 RGUI |
| 1 | Reserved, always 0 |
| 2–7 | Up to six pressed key usages (Keyboard/Keypad page), unused slots 0; all six are `0x01` (ErrorRollOver) when more than six keys are down |

Output, 1 byte: bit 0 Num Lock, 1 Caps Lock, 2 Scroll Lock, 3 Compose, 4 Kana; 3 bits padding.

Example: Ctrl+Shift+Esc is `03 00 29 00 00 00 00 00`.

### Consumer-control report (interface 1)

Report descriptor: `05 0c 09 01 a1 01 15 00 26 ff 03 19 00 2a ff 03 95 01 75 10 81 00 c0`

Input, 2 bytes: one Consumer page usage, little-endian, 0 when nothing is pressed. Examples:
Volume Increment `e9 00`, Volume Decrement `ea 00`, Mute `e2 00`, release `00 00`.

### Vendor configuration report (interface 2)

Report descriptor: `06 00 ff 09 01 a1 01 09 02 15 00 26 ff 00 75 08 95 40 b1 02 c0`

A single 64-byte Feature report (Vendor page `0xFF00`), read with `GET_REPORT` and written with
`SET_REPORT`. It has no input or output reports, so Linux and Windows bind no driver to it beyond
generic HID access (hidraw on Linux). `usb_hid` passes the bytes to handlers the application
registers; the bridge uses it for macro configuration ([macros.md](macros.md)).
`CFG_TUD_HID_EP_BUFSIZE` is 64 so TinyUSB's control buffer holds this report.

## Public API (`usb_hid/usb_hid.h`)

| Function | Behaviour |
| --- | --- |
| `usb_hid_init()` | Start TinyUSB and connect to the host. Call once. |
| `usb_hid_task()` | Run TinyUSB and send queued reports. Call every main-loop iteration. |
| `usb_hid_ready()` | True when configured by the host and not suspended. |
| `usb_kbd_key_down(usage)` / `usb_kbd_key_up(usage)` | Press or release one key. `usage` is a `HID_KEY_*` value, `0x04`–`0xE7`; `0xE0`–`0xE7` are the modifiers. Returns false for other values. Repeated presses or releases change nothing. |
| `usb_kbd_release_all()` | Release every key and modifier. |
| `usb_kbd_set_state(modifiers, keys, count)` | Replace the whole keyboard state, for forwarding complete reports. Codes below `0x04` are ignored, so the caller must handle ErrorRollOver from a source keyboard. |
| `usb_kbd_leds()` | Host LED state (`KEYBOARD_LED_*` mask). |
| `usb_consumer_press(usage)` / `usb_consumer_release()` | Press one `HID_USAGE_CONSUMER_*` usage, replacing any previous one, or release it. |
| `usb_hid_set_vendor_handlers(set, get)` | Handle the vendor feature report. `set` gets the bytes the host wrote; `get` fills 64 bytes and returns the length, or 0 to refuse. They run inside `usb_hid_task()` during the control transfer, so they must be quick. Without handlers both requests are refused. |

How reports are produced:

- Every state change queues one complete report (32 keyboard, 8 consumer). `usb_hid_task()` sends one
  report per interface whenever the host has collected the previous one, so a tap made between two
  polls still reaches the host as a press and a release. Identical consecutive reports are skipped.
- If a queue fills, the newest entry is overwritten: an intermediate state may be lost, but the final
  state always arrives.
- The keyboard holds any number of keys internally and reports up to six, in usage order. A seventh
  key turns every slot into ErrorRollOver until a key is released; hosts then keep the previous keys.
- Changes made while the device is not configured are not queued.

How stuck keys are prevented:

| Event | Result |
| --- | --- |
| Pico resets or USB is unplugged | The host drops the device and releases its keys itself (Linux checked). On re-enumeration all state starts released. |
| Host configures, de-configures or resets the bus | Key state and queues are cleared. |
| Host suspends | Key state and queues are cleared and an all-released report is sent after resume. A key press while suspended asks the host to wake up, if it allowed remote wakeup. |
| Application wants to stop (for example on BLE disconnect) | Call `usb_kbd_release_all()` and `usb_consumer_release()`. |

## Test harness

The harness never starts by itself, because it types into whatever window has focus. Start it with
**BOOTSEL** (pressing BOOTSEL again stops it) or from the UART console:

| Key | Action |
| --- | --- |
| `t` | Run the sequence |
| `x` | Stop and release everything |
| `h` | Hold Left Shift + A until `x` or reset (for stuck-key tests) |
| `?` | Help |

The console also prints every host LED change.

Sequence, about 10 seconds; the typed text assumes the host uses a US or UK layout:

1. Type `Hello Pico 2`.
2. Enter.
3. Ctrl+A (select all; start of line in a shell).
4. End, Enter, to deselect and start a new line.
5. Six keys pressed together: `asdfgh`.
6. Shift plus six keys together: `QWERTY`.
7. Seven keys together: the host types `zxcvbn` and ignores `m` (rollover), then Enter.
8. Volume up ×2, volume down ×2, mute, mute again, so the volume ends where it started.
9. Ctrl+Shift+Esc, which opens Task Manager on Windows. It comes last because Task Manager takes focus.

## Testing on Linux

Check enumeration:

```bash
lsusb -d 046D:C31C                    # "Logitech USB Keyboard"
lsusb -v -d 046D:C31C | less          # descriptors
grep -A8 'Pico 2 W' /proc/bus/input/devices   # two input devices: keyboard (kbd leds) and consumer
```

Run the sequence without letting it type into the desktop. The tool grabs the device's input nodes
exclusively, prints key events and raw reports, and ends with the reconstructed text and any keys
still down:

```bash
tools/usb_hid_capture.py --trigger /dev/ttyACM0 --seconds 15
tools/usb_hid_capture.py --led caps --seconds 2   # host → device LED report; the console prints it
```

Expected summary: `typed text (US layout): 'Hello Pico 2\na\nasdfghQWERTYzxcvbn\n'`. The `a` is the
Ctrl+A; the summary ignores Ctrl. Then `keys still down at end: none`.

To watch it type for real, open a text editor, give it focus, and press BOOTSEL.

## Testing on Windows

1. Plug in the Pico. No driver prompt should appear.
2. Device Manager › Keyboards shows **HID Keyboard Device**. Human Interface Devices shows
   **USB Input Device** (twice) and **HID-compliant consumer control device**.
3. Open Notepad, click into it, and press BOOTSEL. Expect the text from the sequence above, the volume
   on-screen display moving up, down, then muting and unmuting, and finally Task Manager opening.
4. Caps Lock on another keyboard should print `host LEDs 0x02` on the UART console, because Windows
   shares lock state across keyboards.

If you change a descriptor, bump `USB_BCD_DEVICE` in `usb_descriptors.c` or uninstall the device in
Device Manager, because Windows reuses cached descriptors.

## Test results (11 Dec 2026, Linux)

| Check | Result |
| --- | --- |
| Enumeration | Pass: `046D:C31C` with strings and serial; `usbhid` bound to both interfaces; keyboard input device (kbd, leds, sysrq) and Consumer Control input device created |
| Text and Enter | Pass: `Hello Pico 2` + Enter |
| Ctrl+A, Ctrl+Shift+Esc | Pass: reports `01 00 04…`, `03 00 29…`, modifiers released in reverse order |
| Six simultaneous keys, with and without Shift | Pass: `asdfgh`, `QWERTY` |
| Seven keys | Pass: ErrorRollOver report; host kept six keys, `m` ignored |
| Volume up/down, mute | Pass: `e9 00`, `ea 00`, `e2 00`, each followed by `00 00` |
| Host LEDs | Pass: Caps Lock on/off received as `0x02` / `0x00` |
| No stuck keys | Pass: none at the end of the sequence; `x` mid-keystroke released at once; a SWD reset with Shift+A held made Linux release both keys |
| Clean build | Pass: an empty build directory configures and builds with no warnings (36 KB code, 5.8 KB RAM) |

Not tested yet: Windows, the BOOTSEL trigger, and host suspend/resume with remote wakeup (suspending
the device on Linux needs root).
