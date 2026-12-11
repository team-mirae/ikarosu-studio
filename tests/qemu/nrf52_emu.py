#!/usr/bin/env python3
"""nRF52 emulator (docs/spec/bluetooth.md "nRF52 emulator model") on a byte stream: QEMU's USART2 via a socket.
QEMU and tests only; never connected to hardware. The address is invented."""
import threading
import time

ADDR = bytes([0xA1, 0xB2, 0xC3, 0xD4, 0xE5, 0xC6])


class Nrf52:
    def __init__(self, sock, mask=0x01, boot_ms=50, auto_connect=True):
        self.sock = sock
        self.mask = mask
        self.slot = 0
        self.connected = False
        self.auto_connect = auto_connect
        self.frames = []          # (time, bytes) received from the firmware
        self.battery = None
        self.lock = threading.Lock()
        self.timers = []
        self.buf = b""
        self.alive = True
        threading.Thread(target=self._reader, daemon=True).start()
        self.later(boot_ms / 1000, self.announce)

    def send(self, *b):
        try:
            self.sock.sendall(bytes(b))
        except OSError:
            self.alive = False

    def later(self, s, fn, *a):
        t = threading.Timer(s, fn, a)
        t.daemon = True
        t.start()

    def announce(self):
        self.send(0xFA, 0x08, 0x04, 0x04, *ADDR)
        self.send(0xFA, 0x06, 0x04, 0x03, 0x30, 0x32, 0x30, 0x31)
        self.send(0xFA, 0x04, 0x04, 0x06, 0x05, self.mask)

    def link(self, s):
        self.send(0xFA, 0x04, 0x04, 0x06, s, 0x00)

    def _reader(self):
        while self.alive:
            try:
                d = self.sock.recv(256)
            except OSError:
                break
            if not d:
                break
            self.buf += d
            while True:
                i = self.buf.find(b"\xFD")
                if i < 0:
                    self.buf = b""
                    break
                self.buf = self.buf[i:]
                if len(self.buf) < 2 or len(self.buf) < self.buf[1] + 2:
                    break
                f = self.buf[: self.buf[1] + 2]
                self.buf = self.buf[len(f):]
                with self.lock:
                    self.frames.append((time.time(), f))
                self.handle(f)

    def handle(self, f):
        t = f[2]
        if t != 0x04:
            return  # HID frames: recorded
        c, s = f[3], f[4] if len(f) > 4 else None
        if (c, s) == (0x03, 0x00):
            self.send(0xFA, 0x06, 0x04, 0x03, 0x30, 0x32, 0x30, 0x31)
        elif (c, s) == (0x04, 0x00):
            self.send(0xFA, 0x08, 0x04, 0x04, *ADDR)
        elif (c, s) == (0x06, 0x05):
            self.send(0xFA, 0x04, 0x04, 0x06, 0x05, self.mask)
        elif (c, s) == (0x06, 0x06):
            self.battery = f[5] << 8 | f[6]
        elif (c, s) == (0x01, 0x00):
            self.slot = f[5]
            if self.mask >> (f[5] - 1) & 1:
                self.link(0x00)
                if self.auto_connect:
                    self.connected = True
                    self.later(0.3, self.link, 0x02)
                    self.later(0.45, self.link, 0x02)
        elif (c, s) == (0x01, 0x02):
            self.slot = f[5]
            self.mask &= ~(1 << (f[5] - 1))
            self.link(0x00)
        elif (c, s) == (0x01, 0x06):
            if self.connected:
                self.connected = False
                self.link(0x04)
                self.later(0.15, self.link, 0x04)

    def host_pairs(self):
        """Scripted: a host completes pairing on the slot being paired."""
        self.mask |= 1 << (self.slot - 1)
        self.connected = True
        self.link(0x02)
        self.later(0.15, self.link, 0x02)
        self.send(0xFA, 0x04, 0x04, 0x06, 0x05, self.mask)

    def got(self, *prefix):
        with self.lock:
            return [f for _, f in self.frames if f[: len(prefix)] == bytes(prefix)]
