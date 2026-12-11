#!/usr/bin/env python3
"""Run the QEMU build of the keyboard firmware (make -C firmware QEMU=1) with an EEPROM dump and talk to its
console on QEMU's serial0.  Usage: kbd_console.py EEPROM.bin [AT-command ...]  (QEMU only, never hardware)."""
import os, select, subprocess, sys, time

here = os.path.dirname(os.path.abspath(__file__))
fw = os.path.join(here, "..", "..", "firmware")
EE_ADDR = 0x20010000


def start(eeprom, usart2_socket=None):
    out = os.path.join(here, "build")
    os.makedirs(out, exist_ok=True)
    subprocess.run(["arm-none-eabi-gcc", "-mcpu=cortex-m4", "-mthumb", "-nostdlib", "-Wl,-Ttext=0x08000000",
                    "-Wl,-e,0x08000000", "-o", os.path.join(out, "stub.elf"), os.path.join(here, "stub.S")],
                   check=True)
    subprocess.run(["make", "-s", "-C", fw, "QEMU=1", "build/qemu/ikarosu-kbd-qemu.elf"], check=True,
                   stdout=subprocess.DEVNULL)
    # QEMU's generic loader refuses raw files in RAM on this board (no machine RAM size); an ELF loads anywhere.
    ee_elf = os.path.join(out, "eeprom.elf")
    subprocess.run(["arm-none-eabi-ld", "-e", "0", "--section-start=.data=0x%08x" % EE_ADDR, "-b", "binary",
                    os.path.basename(eeprom), "-o", ee_elf], check=True, cwd=os.path.dirname(os.path.abspath(eeprom)))
    return subprocess.Popen(
        ["qemu-system-arm", "-M", "b-l475e-iot01a", "-display", "none", "-monitor", "none", "-serial", "stdio"]
        + (["-serial", "unix:%s,server=on,wait=on" % usart2_socket] if usart2_socket else []) + [
         "-semihosting-config", "enable=on,target=native", "-kernel", os.path.join(out, "stub.elf"),
         "-device", "loader,file=" + os.path.join(fw, "build/qemu/ikarosu-kbd-qemu.elf"),
         "-device", "loader,file=" + ee_elf],
        stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)


def read_until(p, end, timeout):
    buf, t0 = b"", time.time()
    while time.time() - t0 < timeout:
        r, _, _ = select.select([p.stdout], [], [], 0.2)
        if r:
            c = os.read(p.stdout.fileno(), 4096)
            if not c:
                break
            buf += c
            if any(e in buf for e in end):
                break
    return buf.decode(errors="replace")


def command(p, cmd, timeout=10.0):
    if p.poll() is not None:
        sys.exit("qemu exited (%d): %s" % (p.returncode, p.stdout.read().decode(errors="replace")))
    p.stdin.write(cmd.encode() + b"\r")
    p.stdin.flush()
    return read_until(p, [b"\r\nOK\r\n", b"ERROR"], timeout)


if __name__ == "__main__":
    p = start(sys.argv[1])
    try:
        time.sleep(1.5)  # start-up, then the stored profiles load from the simulated EEPROM
        for c in sys.argv[2:] or ["AT+INFO"]:
            print(">", c)
            print(command(p, c).strip())
    finally:
        p.kill()
