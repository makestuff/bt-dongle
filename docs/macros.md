# Keyboard macros

The bridge types a stored macro of up to 255 characters when you press **Right Ctrl + F1** to
**F12** on the K65. `tools/bridgetool` sets the macros over USB from the Linux PC, and the bridge
saves them in flash so they survive resets, power cycles and firmware updates.

## Right Ctrl + F1–F12 trigger macros, because Fn+F-keys can't

The original plan used Fn+F1–F12. The bridge never sees the Fn key itself, only what each
combination sends, and the measured output rules most of them out:

| Keys | What the K65 sends | Usable as trigger |
| --- | --- | --- |
| Fn+F1 / F2 | Consumer Brightness Down / Up (`0x70` / `0x6F`), twice per press | Yes |
| Fn+F3 / F4 | Win+Tab / Win+E as ordinary keys | No: same as really typing them |
| Fn+F5 / F6 | Nothing (the keyboard adjusts its backlight itself) | No |
| Fn+F7–F9 | Previous / Play-Pause / Next (`0xB6` / `0xCD` / `0xB5`) | Yes |
| Fn+F10–F12 | Mute / Volume Down / Volume Up (`0xE2` / `0xEA` / `0xE9`) | No: same as the volume knob |
| Right Ctrl+F1–F12 | Modifier `0x10` with keys `0x3A`–`0x45` | Yes, all twelve |

Right Ctrl+F*n* plays macro *n*. The trigger is defined in `trigger_slot()` in
`bridge/macro_engine.c`.

- A trigger with no macro bound reaches the PC unchanged.
- A bound trigger's F-key never reaches the PC. Right Ctrl does, briefly, because the bridge
  cannot know an F-key will follow. Most applications ignore a lone Ctrl tap; virtual machines
  that use Right Ctrl as their host key do not.
- The macro is typed with Ctrl released, even if you are still holding it. Afterwards the PC
  sees exactly the keys still held, so holding Right Ctrl and pressing F1 then F2 plays two
  macros.

## Using bridgetool

```bash
tools/bridgetool macro 1 'Hello world!\n'   # bind "Hello world!" + Enter to Right Ctrl+F1
tools/bridgetool macro 1                    # show slot 1
tools/bridgetool macro                      # show all slots
tools/bridgetool macro 1 ''                 # clear slot 1
```

`bridgetool` also clones the BLE identity between dongles ([cloning.md](cloning.md)).

- **Escapes:** `\n` is Enter, `\t` is Tab, `\\` is a backslash. Use single quotes, because bash
  expands `!` inside double quotes.
- **Characters:** every printable ASCII character works, plus `£` and `¬` on the UK layout. The
  tool refuses anything the layout cannot type without AltGr (such as `é` or `€`).
- **Layout:** the tool converts characters into key presses for the PC's layout, which it reads
  from `setxkbmap -query` (`gb` here), or `--layout gb|us`. The bridge stores key presses, not
  characters, so after changing the PC's layout, set the macros again.
- **Verification:** the tool reads every macro back and waits for the flash save before it
  exits, so unplugging afterwards is safe.
- **Access:** it needs read/write access to `/dev/hidraw*`. A local desktop session has it
  through udev's uaccess ACLs; otherwise use sudo or a udev rule.
- **Device:** it finds the bridge by VID:PID `046D:C31C`, product name and the vendor report
  descriptor. `--device /dev/hidrawN` overrides that.

## Playback

Each character is a key press held for 10 ms followed by a 10 ms gap, so a 255-character macro
takes about 5 s. Capital letters and shifted symbols press Left Shift around the key. The timing
is `HOLD_MS` and `GAP_MS` in `bridge/macro_engine.c`.

While a macro plays:

- Keys typed on the K65 are tracked but not sent. When the macro ends, the PC gets the keys
  still held.
- Other triggers are ignored. Volume and media keys keep working.
- Disconnecting the keyboard, overflowing the event queue, or the PC unplugging or suspending
  the bridge stops the macro and releases all keys.

## Storage

Each macro is stored as one byte per key press: bits 0–6 are the Keyboard page usage, and bit 7
adds Shift. All twelve slots form one record with a sequence number and a CRC-32. The bridge
keeps a RAM copy and writes changes from the main loop, alternating between two flash sectors.

| Flash offset | Contents |
| --- | --- |
| `0x3FA000` | BLE address override for cloning ([cloning.md](cloning.md)) |
| `0x3FB000`, `0x3FC000` | Macro records A and B (`PICO_FLASH_BANK_STORAGE_OFFSET` − 8 KB) |
| `0x3FD000`–`0x3FEFFF` | BTstack bonds |
| `0x3FF000` | Left unused for the RP2350-E10 erratum |

At boot the newest record with a valid CRC wins. A power cut during a save loses only that
change. Erasing the newest sector made the bridge fall back to the previous save. A save takes
about 50 ms with interrupts off. The BLE link and USB survive that, and key events are delayed.

## Configuration protocol

bridgetool talks to USB interface 2, a vendor-defined HID interface with one 64-byte feature
report and no report ID (see [usb-hid.md](usb-hid.md)). The same channel carries bond cloning
([cloning.md](cloning.md)); a GET response's stream byte says which it describes. Every report
has an 8-byte header followed by up to 56 bytes of payload.

Host to bridge (`SET_REPORT`, Feature):

| Byte | Content |
| --- | --- |
| 0 | Command: 0x01 = write, 0x02 = commit, 0x03 = select |
| 1 | Slot, 0–11 |
| 2 | Write and select: offset. Commit: macro length (0 clears the slot) |
| 3 | Write: number of keystrokes in this report, at most 56 |
| 8–63 | Write: keystrokes |

- **Write** copies the keystrokes into a 255-byte staging buffer at the given offset.
- **Commit** stores the first *length* staged keystrokes as the slot's macro and schedules a
  flash save.
- **Select** chooses which slot and offset `GET_REPORT` returns.

Bridge to host (`GET_REPORT`, Feature):

| Byte | Content |
| --- | --- |
| 0 | Protocol version, 2 |
| 1 | Status: 0 OK, 1 saving to flash, 2 last command rejected, 3 flash write failed |
| 2 | Stream: 0 for this macro response |
| 3, 4 | Selected slot and offset |
| 5 | Length of the selected slot's macro |
| 6, 7 | Number of slots (12) and maximum length (255) |
| 8–63 | The selected slot's keystrokes from the selected offset |

Setting a macro takes these steps: write the chunks, commit, read back with select and get, then
poll the status until it is no longer "saving". The command constants are in
`bridge/config_protocol.h`; `bridge/config_channel.c` routes each command to
`bridge/macro_config.c` or `bridge/bond_transfer.c`.

## Test results (11 Dec 2026, Linux)

| Test | Result |
| --- | --- |
| Set, show, clear, list | Pass |
| Rejected input | Pass: 256 characters, `é`, an unknown escape and slot 13 are all refused before anything is sent |
| Playback of a 64-character macro of every UK symbol, captured with `usb_hid_capture.py` | Pass: the decoded output matches exactly; 20 ms per character |
| Playback of 255 × `x` | Pass: 255 separate presses in 5.1 s |
| Stuck keys after playback | Pass: none |
| Macros after a reset | Pass: unchanged; the K65 reconnected from its bond |
| Power cut during a save (newest sector erased) | Pass: the previous save loaded |

The console command `m` followed by `1`–`9`, `0`, `-` or `=` plays macro 1–12 without the
keyboard. The tests above used it.
