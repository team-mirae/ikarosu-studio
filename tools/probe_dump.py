#!/usr/bin/env python3
"""Talk to hhkb-studio-re-prober's AT console (stdlib only).

  probe_dump.py PORT info
  probe_dump.py PORT cmd 'AT+...'
  probe_dump.py PORT flash OUT.bin [ADDR LEN]   AT+DUMP, verifies the on-chip CRC-32
  probe_dump.py PORT eeprom OUT.bin [SIZE]       AT+EEREAD at 0x54 on PB9/PB8, 32-byte chunks
"""
import os, sys, termios, time, tty, zlib, select

class Port:
    def __init__(self, path):
        self.fd = os.open(path, os.O_RDWR | os.O_NOCTTY)
        tty.setraw(self.fd)
        termios.tcflush(self.fd, termios.TCIOFLUSH)
        self.buf = b""

    def readline(self, timeout):
        end = time.time() + timeout
        while b"\n" not in self.buf:
            left = end - time.time()
            if left <= 0:
                raise TimeoutError("no reply line")
            r, _, _ = select.select([self.fd], [], [], left)
            if r:
                self.buf += os.read(self.fd, 4096)
        line, self.buf = self.buf.split(b"\n", 1)
        return line.decode(errors="replace").strip()

    def cmd(self, c, timeout=10):
        os.write(self.fd, c.encode() + b"\r")
        out = []
        while True:
            l = self.readline(timeout)
            if not l:
                continue
            if l == "OK":
                return out
            if l.startswith("ERROR"):
                raise RuntimeError(f"{c}: {l}")
            out.append(l)

def main():
    port, verb = sys.argv[1], sys.argv[2]
    p = Port(port)
    p.cmd("AT")
    if verb == "info":
        print("\n".join(p.cmd("AT+INFO")))
    elif verb == "cmd":
        print("\n".join(p.cmd(sys.argv[3], timeout=30)))
    elif verb == "flash":
        addr = int(sys.argv[4], 16) if len(sys.argv) > 4 else 0x08000000
        ln = int(sys.argv[5], 16) if len(sys.argv) > 5 else 0x40000
        lines = p.cmd(f"AT+DUMP={addr:08x},{ln:x}", timeout=30)
        data, crc_line = bytearray(), None
        for l in lines:
            if l.startswith("+DUMP: "):
                a, h = l[7:].split()
                assert int(a, 16) == addr + len(data), f"gap at {a}"
                data += bytes.fromhex(h)
            elif l.startswith("+CRC: "):
                crc_line = l
        dev_crc = int(crc_line.split("crc32=")[1].split()[0], 16)
        assert len(data) == ln, (len(data), ln)
        assert zlib.crc32(data) == dev_crc, "CRC mismatch"
        open(sys.argv[3], "wb").write(data)
        print(f"{sys.argv[3]}: {len(data)} bytes, crc32 {dev_crc:08x} (matches device)")
    elif verb == "eeprom":
        size = int(sys.argv[4], 16) if len(sys.argv) > 4 else 0x10000
        data, last_lease = bytearray(), 0
        for off in range(0, size, 32):
            if time.time() - last_lease > 20:
                p.cmd("AT+I2CLEASE=30000")
                last_lease = time.time()
            for attempt in range(3):
                try:
                    r = p.cmd(f"AT+EEREAD=PB9,PB8,54,{off:x},20")
                    break
                except RuntimeError as e:
                    if attempt == 2:
                        raise
                    print("retry", off, e, file=sys.stderr)
                    time.sleep(0.05)
            l = [x for x in r if x.startswith("+EE: ")][0]
            assert f"off=0x{off:04x}" in l, l
            data += bytes.fromhex(l.split("data=")[1])
            if off % 0x1000 == 0:
                print(f"  0x{off:05x}", file=sys.stderr)
        p.cmd("AT+I2CLEASE=0")
        open(sys.argv[3], "wb").write(data)
        print(f"{sys.argv[3]}: {len(data)} bytes")
    else:
        sys.exit(__doc__)

if __name__ == "__main__":
    main()
