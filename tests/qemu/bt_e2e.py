#!/usr/bin/env python3
"""End-to-end Bluetooth check in QEMU: the keyboard firmware's QEMU build with the nRF52 emulator on USART2
(bluetooth.md vectors 2, 3, 5, 6, 7, 15 through the real firmware). Usage: bt_e2e.py [EEPROM.bin]"""
import os, socket, sys, tempfile, time

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import kbd_console  # noqa: E402
from nrf52_emu import Nrf52  # noqa: E402

fails = 0


def check(ok, what):
    global fails
    print(("ok    " if ok else "FAIL  ") + what)
    fails += 0 if ok else 1


def stat(p):
    out = kbd_console.command(p, "AT+BTSTAT")
    line = [l for l in out.splitlines() if l.startswith("+BTSTAT")]
    return dict(kv.split("=", 1) for kv in line[0].split(": ", 1)[1].split()) if line else {}


def wait_for(p, key, want, timeout=5.0):
    t0 = time.time()
    while time.time() - t0 < timeout:
        s = stat(p)
        if s.get(key) == want:
            return s
        time.sleep(0.2)
    return stat(p)


def main():
    eeprom = sys.argv[1] if len(sys.argv) > 1 else None
    tmp = tempfile.mkdtemp()
    if not eeprom:
        eeprom = os.path.join(tmp, "blank.bin")
        open(eeprom, "wb").write(bytes(32768))
    sock_path = os.path.join(tmp, "usart2")
    p = kbd_console.start(eeprom, sock_path)
    try:
        for _ in range(100):
            if os.path.exists(sock_path):
                break
            time.sleep(0.05)
        s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        s.connect(sock_path)
        emu = Nrf52(s, mask=0x01, boot_ms=200)
        time.sleep(1.5)

        st = wait_for(p, "present", "1")
        check(st.get("present") == "1" and st.get("version") == "0201", "nRF52 present, version 0201: %s" % st)
        check(st.get("output") == "USB" and st.get("mask") == "1", "output USB at start-up, mask 1")
        check(len(emu.got(0xFD, 0x03, 0x04, 0x01, 0x06)) >= 1, "start-up on USB sends 01 06")
        addr = kbd_console.command(p, "AT+BTADDR")
        check("+BTADDR: c6:e5:d4:c3:b2:a1" in addr, "address shown most significant first")

        kbd_console.command(p, "AT+BT=1")
        st = wait_for(p, "link", "connected")
        check(st.get("output") == "BT1" and st.get("link") == "connected", "AT+BT=1 connects slot 1: %s" % st)
        check(len(emu.got(0xFD, 0x04, 0x04, 0x01, 0x00, 0x01)) >= 1, "01 00 01 sent")
        time.sleep(0.3)
        check(emu.battery == 600, "battery level 600 (USB power) sent on connection: %s" % emu.battery)

        kbd_console.command(p, "AT+BTPAIR=2")
        st = wait_for(p, "link", "pairing")
        check(st.get("output") == "BT2" and st.get("link") == "pairing", "AT+BTPAIR=2 pairs: %s" % st)
        check(len(emu.got(0xFD, 0x04, 0x04, 0x01, 0x02, 0x02)) >= 1, "01 02 02 sent")
        emu.host_pairs()
        st = wait_for(p, "link", "connected")
        check(st.get("link") == "connected" and st.get("mask") == "3", "host paired: connected, mask 3: %s" % st)

        n = len(emu.got(0xFD, 0x03, 0x04, 0x01, 0x06))
        kbd_console.command(p, "AT+BT=USB")
        st = wait_for(p, "output", "USB")
        time.sleep(0.2)
        check(st.get("output") == "USB" and len(emu.got(0xFD, 0x03, 0x04, 0x01, 0x06)) > n, "AT+BT=USB: 01 06")
        pw = kbd_console.command(p, "AT+POWER")
        check("+POWER: vbus=1" in pw and "band=usb" in pw, "AT+POWER on (QEMU) USB power: %s" % pw.strip())
        st = stat(p)
        check(st.get("rx_errors") == "0" and st.get("cmd_timeouts") == "0", "no errors or timeouts: %s" % st)
    finally:
        p.kill()
    print("bt_e2e: %d failed" % fails)
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
