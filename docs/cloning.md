# Cloning a dongle's BLE identity

Two dongles can share one Bluetooth identity, so a keyboard bonded to the first reconnects to the
second without re-pairing. Export one dongle's identity to a file, import it onto a fresh dongle
(with this firmware), and the keyboard treats them as the same host. Keep one at the office and
one at home: slot 1 on the K65 connects to whichever is in range, 2 km apart, oblivious to there
being two.

`tools/bridgetool`:

```bash
tools/bridgetool bond export home.bond   # read this dongle's identity into a file (mode 600)
tools/bridgetool bond import home.bond   # write it onto a fresh dongle, which then reboots
```

## A clone needs the address and the keys

A keyboard recognises its bonded host by **both** the host's Bluetooth address and the keys they
exchanged, so a clone copies two things:

1. **The dongle's own Bluetooth address.** Each Pico W derives its address from its Wi-Fi MAC, so
   two are different out of the box. The CYW43 radio lets the firmware override the address at
   startup (the vendor command `0xFC01`). The import stores the original's address in a dedicated
   flash sector (`0x3FA000`), and every boot the firmware applies it after the controller reports
   its version and before BTstack sets the address. Without this, the keyboard would see a
   stranger even with the right keys.

2. **The bonds.** For each bonded keyboard: the long-term key (LTK), EDIV, rand, the keyboard's
   identity address and IRK, and the key size and authentication flags. These come from BTstack's
   `le_device_db`. The import writes them back with `le_device_db_add` and
   `le_device_db_encryption_set`, which persist them to the normal bond storage.

Once both match, re-encryption with the keyboard succeeds on either dongle.

## The file is a secret

The file holds the LTK in plaintext. That key is the whole secret for impersonating your dongle
to the keyboard: anyone with the file can pair a device as your dongle. `bridgetool` creates it
with permissions `600` (owner read/write only). Treat it like a private key, and delete copies
you do not need.

## Import reboots the dongle

Importing replaces the dongle's address override and **all** of its bonds, then reboots so the
new address takes effect. `bridgetool` reports the reboot. Export does not change anything.

Import a fresh or repurposed dongle, not one you still use with its own bonds, because import
deletes them.

## Converting a BlueZ bond (e.g. from a Raspberry Pi)

If a keyboard is already bonded to a Linux host running BlueZ, `bridgetool bond from-bluez` turns
that bond into a `.bond` file, so a Pico can take over as that host without re-pairing. It reads
BlueZ's bond files (over SSH with `--host`, or locally), finds the device by its BlueZ name, and
writes the file; it does not touch the dongle.

```bash
tools/bridgetool bond from-bluez --host living-room --name 'K65 PLUS BLE1' k65.bond
tools/bridgetool bond import k65.bond        # on a fresh Pico, which then reboots
```

- **`--name`** is the device's BlueZ name (`Name=` in its info file, shown by `bluetoothctl`). Use
  it instead of the address, which changes per keyboard slot.
- **`--host`** is an SSH host whose `/var/lib/bluetooth` holds the bond; reading it needs root, so
  the tool runs `sudo` there (set up passwordless `ssh` and `sudo`, as for `ssh host "sudo cat …"`).
  Omit `--host` to read the local machine (run the tool with `sudo`).
- **`--peer AA:BB:…`** picks one device when several share a name (the tool lists them and asks).
- **`--adapter AA:BB:…`** overrides the address to clone; by default it is the BlueZ adapter's
  address, which is the host the keyboard bonded to and the address the Pico will take on.

The cloned dongle takes on the Linux host's adapter address, so the keyboard reaches it on the
slot that was bonded to that host. The original host still has its bond; power the two apart, as
with any clone.

### Byte order

BlueZ and BTstack store the 16-byte keys in opposite orders: BlueZ writes the LTK and IRK
little-endian (as sent over the air), while BTstack, and so the `.bond` file, stores them
big-endian. The converter reverses both keys, stores Rand big-endian and EDIV little-endian, and
copies the addresses in display order. The result is byte-for-byte what the dongle's own export
produces for the same bond.

## File format

Little-endian, device-independent:

| Field | Bytes | Notes |
| --- | --- | --- |
| Magic | 4 | `PFB1` |
| Version | 1 | 1 |
| Entry count | 1 | number of bonds, 0–16 |
| Local address | 6 | the dongle's own BLE address |
| Entries | 53 each | one per bond |

Each entry: address type (1), identity address (6), IRK (16), LTK (16), rand (8), EDIV (2), key
size (1), authenticated (1), authorized (1), secure connection (1).

## Protocol

Cloning uses the same vendor feature report as macros ([macros.md](macros.md)), interface 2. A
GET response's stream byte (2) is 1 for bond responses. Command constants are in
`bridge/config_protocol.h`; `bridge/bond_transfer.c` handles them.

Host to dongle (`SET_REPORT`, Feature):

| Command | Byte 0 | Other bytes | Effect |
| --- | --- | --- | --- |
| Export | `0x10` | [2,3] read offset | Offset 0 snapshots the live identity; sets the read offset |
| Import begin | `0x20` | — | Clears the import staging buffer |
| Import write | `0x21` | [2,3] offset, [4] count, [8..] bytes | Copies bytes into staging |
| Import commit | `0x22` | [2,3] total length | Validates staging; on success applies and reboots |

Dongle to host (`GET_REPORT`, Feature), bond stream:

| Byte | Content |
| --- | --- |
| 0 | Protocol version, 2 |
| 1 | Status: 0 OK, 2 last command rejected, 4 applied, rebooting |
| 2 | Stream: 1 for a bond response |
| 4, 5 | Read offset |
| 6, 7 | Total export length |
| 8–63 | Export bytes from the read offset |

Export reads the blob in 56-byte chunks until it has the whole length. Import sends begin, the
chunks, then commit, and reads the status; the dongle reboots about half a second later, dropping
USB.

## Limitations

- **Re-pairing drifts.** Pairing a new keyboard or re-pairing on one dongle makes the other stale
  until you export and import again.
- **Keep them apart.** The keyboard connects to one host at a time, so the two dongles must not be
  near the same keyboard at once. Two kilometres apart is fine.
- **Same firmware.** The flash layout (address override at `0x3FA000`, bonds in the last sectors)
  must match, so import onto a dongle running this firmware.

## Test results (11 Dec 2026)

The address override is verified end to end on hardware. Full import across two physical dongles
is not yet tested (needs a second Pico 2 W); the export, protocol framing and validation are.

| Test | Result |
| --- | --- |
| Export | Pass: the file is `PFB1`, 12 + 53 × *n* bytes, mode 600, with the right local and bond addresses |
| Address override takes effect | Pass: with an override set, `gap_local_bd_addr` and the `s` status report the overridden address, not the default |
| Clone reconnects | Pass: with the override set to the K65's bonded host address and the matching bond present, the dongle re-encrypted with the K65 and the keyboard worked |
| Override cleared | Pass: with no override, the dongle uses its own address again |
| Malformed import rejected | Pass: a blob whose length and entry count disagree is refused at commit; no bonds change and nothing reboots |
| BlueZ conversion | Pass: `from-bluez` on a real Raspberry Pi bond produced a file whose reversed LTK and IRK, Rand and EDIV match the BlueZ `info` file exactly |
| Full two-dongle import | Pending hardware (a second Pico 2 W) |

The override was tested by writing only the identity sector (`0x3FA000`) over SWD, so the
development pair's bonds were never touched.
