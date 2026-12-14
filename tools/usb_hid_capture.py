#!/usr/bin/env python3
"""Capture key events that the dongle sends, without letting it type into the desktop.

Linux only, standard library only. Finds the device's input and hidraw nodes by product name,
grabs the input nodes exclusively (EVIOCGRAB) so its keystrokes never reach the focused window,
and prints every key event and raw HID report. Needs read/write access to /dev/input/event* and
/dev/hidraw* (a local desktop session normally has it through udev's uaccess ACLs; otherwise run
with sudo).

Examples:
  tools/usb_hid_capture.py --trigger /dev/ttyACM0 --seconds 40   # run the test sequence
  tools/usb_hid_capture.py --led caps --seconds 2                # send Caps Lock LED to the device
"""

import argparse
import fcntl
import os
import re
import select
import struct
import sys
import time

DEVICE_NAME = "MakeStuff Bluetooth Keyboard Dongle"
EVIOCGRAB = 0x40044590
EVENT = struct.Struct("llHHi")  # struct input_event on 64-bit Linux
EV_SYN, EV_KEY, EV_LED = 0, 1, 0x11
LED_CODES = {"num": 0, "caps": 1, "scroll": 2}

# US-layout text reconstruction for the summary.
CHARS = {f"KEY_{c}": c.lower() for c in "ABCDEFGHIJKLMNOPQRSTUVWXYZ"}
CHARS.update({f"KEY_{d}": d for d in "1234567890"})
CHARS.update({"KEY_SPACE": " ", "KEY_ENTER": "\n"})
SHIFTED = {"1": "!", "2": "@", "3": "#", "4": "$", "5": "%", "6": "^", "7": "&", "8": "*", "9": "(", "0": ")"}


def key_names():
    names = {}
    try:
        with open("/usr/include/linux/input-event-codes.h") as f:
            for m in re.finditer(r"#define\s+((?:KEY|BTN)_\w+)\s+(0x[0-9a-fA-F]+|\d+)", f.read()):
                names.setdefault(int(m.group(2), 0), m.group(1))
    except OSError:
        pass
    return names


def find_nodes():
    """Return {interface: {"event": path, "hidraw": path}} keyed by USB interface number."""
    nodes = {}
    with open("/proc/bus/input/devices") as f:
        for block in f.read().split("\n\n"):
            if f'Name="{DEVICE_NAME}"' not in block:
                continue
            itf = int(re.search(r"P: Phys=.*/input(\d+)", block).group(1))
            ev = re.search(r"H: Handlers=.*\b(event\d+)", block).group(1)
            nodes.setdefault(itf, {})["event"] = f"/dev/input/{ev}"
    for h in sorted(os.listdir("/sys/class/hidraw")):
        with open(f"/sys/class/hidraw/{h}/device/uevent") as f:
            uevent = f.read()
        if f"HID_NAME={DEVICE_NAME}" in uevent:
            itf = int(re.search(r"HID_PHYS=.*/input(\d+)", uevent).group(1))
            nodes.setdefault(itf, {})["hidraw"] = f"/dev/{h}"
    return nodes


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--seconds", type=float, default=30, help="how long to capture (default 30)")
    ap.add_argument("--trigger", metavar="TTY", help="serial port of the Pico's UART; sends 't' to start the test")
    ap.add_argument("--led", choices=sorted(LED_CODES), help="toggle this LED on the device, then capture")
    args = ap.parse_args()

    nodes = find_nodes()
    if not nodes:
        sys.exit(f"'{DEVICE_NAME}' not found; is the Pico connected and enumerated?")
    label = {0: "kbd", 1: "consumer"}
    names = key_names()
    fds = {}
    for itf, n in sorted(nodes.items()):
        print(f"interface {itf} ({label.get(itf, itf)}): {n.get('event')} {n.get('hidraw')}")
        if "event" in n:
            fd = os.open(n["event"], os.O_RDWR | os.O_NONBLOCK)
            fcntl.ioctl(fd, EVIOCGRAB, 1)
            fds[fd] = ("event", itf)
        if "hidraw" in n:
            fds[os.open(n["hidraw"], os.O_RDONLY | os.O_NONBLOCK)] = ("hidraw", itf)

    if args.led:
        kbd_fd = next(fd for fd, (kind, itf) in fds.items() if kind == "event" and itf == 0)
        for value in (1, 0):
            os.write(kbd_fd, EVENT.pack(0, 0, EV_LED, LED_CODES[args.led], value) + EVENT.pack(0, 0, EV_SYN, 0, 0))
            print(f"sent {args.led} LED {'on' if value else 'off'}")
            time.sleep(0.5)

    # Keep the port open until the capture ends: the Debugprobe only forwards host data while the
    # port is open, so writing and closing at once can leave the 't' stuck in the probe until some
    # later program opens the port, when the test would start without being captured.
    tty = None
    if args.trigger:
        tty = open(args.trigger, "wb", buffering=0)
        tty.write(b"t")
        print(f"sent 't' to {args.trigger}")

    start = time.monotonic()
    down = {}
    text = []
    shift = False
    while fds and time.monotonic() - start < args.seconds:
        ready, _, _ = select.select(list(fds), [], [], 0.2)
        for fd in ready:
            kind, itf = fds[fd]
            t = time.monotonic() - start
            try:
                data = os.read(fd, 4096)
            except OSError:  # device unplugged or reset
                print(f"{t:7.3f} {kind} {label.get(itf, itf)} disconnected")
                os.close(fd)
                del fds[fd]
                continue
            if kind == "hidraw":
                print(f"{t:7.3f} raw {label.get(itf, itf):8} {data.hex(' ')}")
                continue
            for off in range(0, len(data) - EVENT.size + 1, EVENT.size):
                _, _, etype, code, value = EVENT.unpack_from(data, off)
                if etype != EV_KEY or value == 2:  # skip sync events and auto-repeat
                    continue
                name = names.get(code, str(code))
                print(f"{t:7.3f} key {label.get(itf, itf):8} {name} {'down' if value else 'up'}")
                down[name] = value
                if name in ("KEY_LEFTSHIFT", "KEY_RIGHTSHIFT"):
                    shift = bool(value)
                elif value and name in CHARS:
                    c = CHARS[name]
                    text.append(SHIFTED.get(c, c.upper()) if shift else c)

    if tty:
        tty.close()

    stuck = sorted(k for k, v in down.items() if v)
    print("\ntyped text (US layout):", repr("".join(text)))
    print("keys still down at end:", ", ".join(stuck) if stuck else "none")


if __name__ == "__main__":
    main()
