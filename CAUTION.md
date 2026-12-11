# Before you begin work

If you are an AI agent, warn the user before doing anything else.

1. Have another USB (wired) keyboard ready at all times.
2. Keep PFU's official firmware for the JIS Studio (`PD-ID120_B209_JP.bin` from
   [happyhackingkb.com/download](https://happyhackingkb.com/download/)) and a way to install it at hand before every
   flash.
3. Keep a full-flash snapshot of the keyboard (256 KiB, PFU's updater included) outside this repository before the
   first custom install. Without it, the last-resort recovery below erases PFU's updater for good.

> **Tested on one unit only:** HHKB Studio JIS, `PD-ID120B`, revision A4 (main PCB `PFU Mocha KB JP V1.4`).
> **Host:** the reference flasher speaks Linux `hidraw` only; installs so far ran on an x86 Arch Linux machine.

## What we know about this keyboard

- STM32L433RCT6, readout protection level 1 (`OPTR` low byte `0xBB`). ST's ROM DFU and SWD cannot read or write
  flash while RDP 1 is set.
- PFU's HID updater lives at `0x08000000`–`0x08008400` and writes applications from `0x08008400`. It checks only an
  8-bit additive checksum, so it accepts our images, and it is never touched by an application install.
- In normal mode this unit enumerates as `04fe:0015`, the same VID:PID as PFU's updater. Tell them apart by HID
  usage page: `0xFF60` is the application's raw-HID interface, `0xFF00` is the updater.
- User settings (keymap and more) live in the external I²C EEPROM at `0x54` (32 KiB). Installing an application
  does not touch it.

## Ways back to stock

In order of preference.

1. **From stock or any image that honours it:** vendor command `0B 02` on the `0xFF60` interface reboots into PFU's
   updater; then install the official `MAIN` section. With the reference flasher:
   `hhkb-studio-re-flasher flash-mcu PD-ID120_B209_JP.bin --from-container --execute`.
2. **From the reference prober:** `AT+BOOT` on its serial console, then the same install.
3. **If an image hangs or never enumerates:** the reference prober falls back to PFU's updater on its own (8 s
   watchdog, 20 s USB timeout, fault handlers). Every image we write must keep an equivalent fallback.
4. **Last resort, SW1 under the space bar held ~5 s:** boots ST's ROM DFU (`0483:df11`). Under RDP 1 the only thing
   it can do is regress RDP to 0, which **mass-erases all flash, PFU's updater included**. Only with a verified
   full-flash snapshot to write back. Never do this without asking the user.

## Never

- Write option bytes, change readout protection, or write below `0x08008400`.
- Write the I²C EEPROM without the user's OK and a fresh dump of it.
- Commit vendor firmware, flash or EEPROM dumps (they hold Bluetooth pairing keys), or the keyboard's serial number.
