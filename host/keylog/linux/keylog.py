#!/usr/bin/env python3
"""keylog.py: capture an ikarosu-studio keyboard (1209:494C) on Linux without it typing anywhere.

Grabs the keyboard's evdev nodes (EVIOCGRAB: nothing reaches the console or any other reader), reads the raw
reports from its hidraw nodes, and logs every key down and up with its HID usage. Bursts of several keys going
down within a few milliseconds are flagged with ⚠ (one press bringing others with it). The vendor (bada-tide,
usage page 0xFF00) interface is left alone. Standard library only; needs root.

    sudo python3 keylog.py [--seconds N] [--vid 1209 --pid 494c]
"""
import argparse, fcntl, glob, os, select, struct, sys, time

HIDIOCGRDESCSIZE = 0x80044801
HIDIOCGRDESC = 0x90044802
EVIOCGRAB = 0x40044590
BURST_MS = 8

NAMES = {0x28: "Enter", 0x29: "Esc", 0x2A: "Backspace", 0x2B: "Tab", 0x2C: "Space", 0x2D: "- (JIS -)",
         0x2E: "= (JIS ^)", 0x2F: "[ (JIS @)", 0x30: "] (JIS [)", 0x31: "\\", 0x32: "# (JIS ])", 0x33: ";",
         0x34: "' (JIS :)", 0x35: "` (JIS 半角/全角)", 0x36: ",", 0x37: ".", 0x38: "/", 0x39: "Caps Lock",
         0x46: "Print Screen", 0x47: "Scroll Lock", 0x48: "Pause", 0x49: "Insert", 0x4A: "Home", 0x4B: "Page Up",
         0x4C: "Delete", 0x4D: "End", 0x4E: "Page Down", 0x4F: "→", 0x50: "←", 0x51: "↓", 0x52: "↑",
         0x87: "ろ", 0x88: "カタカナ", 0x89: "¥", 0x8A: "変換", 0x8B: "無変換", 0x90: "かな (LANG1)", 0x91: "英数 (LANG2)"}
for i in range(26): NAMES[0x04 + i] = chr(ord("A") + i)
for i, d in enumerate("1234567890"): NAMES[0x1E + i] = d
for i in range(12): NAMES[0x3A + i] = "F%d" % (i + 1)
MODS = ["Left Ctrl", "Left Shift", "Left Alt/Option", "Left GUI/Command",
        "Right Ctrl", "Right Shift", "Right Alt/Option", "Right GUI/Command"]
CONSUMER = {0xE2: "Mute", 0xE9: "Volume Up", 0xEA: "Volume Down", 0xB5: "Next", 0xB6: "Previous",
            0xB7: "Stop", 0xB8: "Eject", 0xCD: "Play/Pause", 0x6F: "Brightness Up", 0x70: "Brightness Down"}
SYSTEM = {1: "System Power Down", 2: "System Sleep", 3: "System Wake Up"}

t0 = time.monotonic()
burst = {"t": None, "keys": []}

def out(s):
    print("%9.3f  %s" % (time.monotonic() - t0, s), flush=True)

def key_down(name):
    now = time.monotonic()
    if burst["t"] is not None and (now - burst["t"]) * 1000 <= BURST_MS:
        burst["keys"].append(name)
    else:
        end_burst()
        burst["keys"] = [name]
    burst["t"] = now

def end_burst():
    if len(burst["keys"]) > 1:
        out("⚠ %d keys went down within %d ms: %s" % (len(burst["keys"]), BURST_MS, ", ".join(burst["keys"])))
    burst["keys"] = []

def find(vid, pid):
    tag = "HID_ID=0003:%08X:%08X" % (vid, pid)
    hidraw = []
    for d in sorted(glob.glob("/sys/class/hidraw/hidraw*")):
        try:
            if tag in open(d + "/device/uevent").read().upper():
                hidraw.append("/dev/" + os.path.basename(d))
        except OSError:
            pass
    events = []
    for d in sorted(glob.glob("/sys/class/input/event*")):
        try:
            v = int(open(d + "/device/id/vendor").read(), 16)
            p = int(open(d + "/device/id/product").read(), 16)
        except OSError:
            continue
        if (v, p) == (vid, pid):
            events.append("/dev/input/" + os.path.basename(d))
    return hidraw, events

def descriptor(fd):
    size = struct.unpack("i", fcntl.ioctl(fd, HIDIOCGRDESCSIZE, b"\0" * 4))[0]
    buf = bytearray(struct.pack("I", size) + b"\0" * 4096)  # mutable: no 1 KiB limit on the ioctl buffer
    fcntl.ioctl(fd, HIDIOCGRDESC, buf, True)
    return bytes(buf[4:4 + size])

def kind(desc):
    if desc[:3] == b"\x06\x00\xff" or desc[:3] == b"\x06\x60\xff":
        return "vendor"
    if desc[:4] == b"\x05\x01\x09\x06":
        return "keyboard"
    if desc[:4] == b"\x05\x01\x09\x02":
        return "extra"
    return "other"

class Keyboard:
    def __init__(self):
        self.mods, self.keys = 0, set()
    def report(self, r):
        if len(r) == 8:          # boot protocol
            mods, keys = r[0], {k for k in r[2:8] if k >= 4}
        elif len(r) >= 2:        # NKRO: modifiers + bitmap
            mods = r[0]
            keys = {i * 8 + b for i, byte in enumerate(r[1:]) for b in range(8) if byte >> b & 1 and i * 8 + b >= 4}
        else:
            return
        for b in range(8):
            if (mods ^ self.mods) >> b & 1:
                if mods >> b & 1:
                    out("↓ %-22s 0x07:0x%02X" % (MODS[b], 0xE0 + b)); key_down(MODS[b])
                else:
                    out("↑ %-22s 0x07:0x%02X" % (MODS[b], 0xE0 + b))
        for k in sorted(keys - self.keys):
            n = NAMES.get(k, "Key"); out("↓ %-22s 0x07:0x%02X" % (n, k)); key_down(n)
        for k in sorted(self.keys - keys):
            out("↑ %-22s 0x07:0x%02X" % (NAMES.get(k, "Key"), k))
        self.mods, self.keys = mods, keys

class Extra:
    def __init__(self):
        self.buttons, self.consumer, self.system = 0, 0, 0
    def report(self, r):
        if not r:
            return
        if r[0] == 1 and len(r) >= 2:
            b = r[1]
            for i in range(5):
                if (b ^ self.buttons) >> i & 1:
                    name = "Button %d" % (i + 1)
                    out("%s %-22s 0x09:0x%02X" % ("↓" if b >> i & 1 else "↑", name, i + 1))
                    if b >> i & 1: key_down(name)
            self.buttons = b
            if len(r) >= 6 and any(r[2:6]):
                out("  mouse x %d y %d wheel %d pan %d" % tuple(struct.unpack("bbbb", bytes(r[2:6]))))
        elif r[0] == 2 and len(r) >= 3:
            u = r[1] | r[2] << 8
            if u != self.consumer:
                if self.consumer: out("↑ %-22s 0x0C:0x%03X" % (CONSUMER.get(self.consumer, "Consumer"), self.consumer))
                if u: out("↓ %-22s 0x0C:0x%03X" % (CONSUMER.get(u, "Consumer"), u)); key_down(CONSUMER.get(u, "Consumer"))
            self.consumer = u
        elif r[0] == 3 and len(r) >= 2:
            v = r[1] & 3
            if v != self.system:
                if self.system: out("↑ %s" % SYSTEM.get(self.system, "System"))
                if v: out("↓ %s" % SYSTEM.get(v, "System")); key_down(SYSTEM.get(v, "System"))
            self.system = v

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--vid", default="1209"); ap.add_argument("--pid", default="494c")
    ap.add_argument("--seconds", type=float, default=0, help="stop after N seconds (0 = until Ctrl-C)")
    ap.add_argument("--raw", action="store_true", help="also print every raw report in hex")
    a = ap.parse_args()
    vid, pid = int(a.vid, 16), int(a.pid, 16)
    hidraw, events = find(vid, pid)
    if not hidraw:
        out("no hidraw node for %04x:%04x" % (vid, pid)); return 1
    grabbed = []
    for e in events:
        fd = os.open(e, os.O_RDONLY | os.O_NONBLOCK)
        try:
            fcntl.ioctl(fd, EVIOCGRAB, 1); grabbed.append(fd)
            out("grabbed %s: its keys reach nothing else" % e)
        except OSError as x:
            out("⚠ could not grab %s: %s" % (e, x)); os.close(fd)
    readers = {}
    for h in hidraw:
        fd = os.open(h, os.O_RDONLY | os.O_NONBLOCK)
        k = kind(descriptor(fd))
        if k in ("vendor", "other"):
            out("left alone %s (%s interface)" % (h, k)); os.close(fd); continue
        readers[fd] = (h, k, Keyboard() if k == "keyboard" else Extra())
        out("reading %s (%s)" % (h, k))
    out("ready: press keys (each line ↓/↑ name code; ⚠ = several keys down within %d ms)" % BURST_MS)
    end = time.monotonic() + a.seconds if a.seconds else None
    try:
        while end is None or time.monotonic() < end:
            r, _, _ = select.select(list(readers), [], [], 0.05)
            if not r and burst["t"] is not None and (time.monotonic() - burst["t"]) * 1000 > BURST_MS:
                end_burst(); burst["t"] = None
            for fd in r:
                try:
                    data = os.read(fd, 64)
                except OSError:
                    continue
                h, k, dec = readers[fd]
                if a.raw:
                    out("   raw %s %s" % (k, data.hex(" ")))
                dec.report(list(data))
    except KeyboardInterrupt:
        pass
    end_burst()
    for fd in grabbed:
        try: fcntl.ioctl(fd, EVIOCGRAB, 0)
        except OSError: pass
        os.close(fd)
    out("released")
    return 0

if __name__ == "__main__":
    sys.exit(main())
