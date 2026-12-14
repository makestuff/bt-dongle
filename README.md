# MakeStuff Bluetooth Keyboard Dongle

A Raspberry Pi Pico 2 W dongle that will present a Bluetooth LE keyboard (Corsair K65 PLUS WIRELESS)
to a PC as a USB keyboard.

| Directory | Contents |
| --- | --- |
| `bridge/` | The BLE keyboard to USB bridge firmware (`ble_usb_bridge`) |
| `usb_hid/` | USB HID keyboard + consumer-control device library (TinyUSB) |
| `usb_hid_test/` | Standalone test firmware for `usb_hid` |
| `tools/` | `bridgetool` (macros and identity cloning) and host-side test tools |
| `docs/bridge.md` | Bridge architecture, pairing, build, console, testing and limitations |
| `docs/usb-hid.md` | USB descriptors, report formats, API and testing |
| `docs/macros.md` | Macros on Right Ctrl+F1–F12, `bridgetool`, storage and protocol |
| `docs/cloning.md` | Cloning one dongle's BLE identity (address + bonds) onto another |

Build (pico-sdk 2.3.1, board `pico2_w`):

```bash
export PICO_SDK_PATH=$HOME/pico/pico-sdk-2.3.1
export PICO_TOOLCHAIN_PATH=$HOME/pico/arm-gnu-toolchain-14.2.rel1-x86_64-arm-none-eabi
cmake -S . -B build -Dpicotool_DIR=$HOME/pico/picotool-2.3.1/picotool && make -C build -j$(nproc)
```

Flash `build/bridge/ble_usb_bridge.uf2` (or `.elf` over SWD), then put the keyboard in pairing mode.
