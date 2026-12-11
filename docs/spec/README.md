# Behaviour specs

Written by spec writers from the reference (see [REENGINEER.md](../../REENGINEER.md), Phase 1). Implementers build
from these files only. No code, no identifiers copied beyond names that are part of an interface (USB IDs, vendor
command bytes, console command names we choose to keep).

## Conventions

- **MUST / MUST NOT / SHOULD / MAY** as in RFC 2119.
- Numbers are hex with `0x` unless marked decimal. Addresses are STM32 bus addresses. Byte strings are written in
  wire or memory order (`48 2e 8b 00`).
- Register names and bit positions come from ST's RM0394 (STM32L43x reference manual) and ARM's Cortex-M4 manuals,
  which implementers may read. A spec names a register only where the behaviour depends on it.
- Every fact carries a confidence tag:

| Tag | Meaning |
|---|---|
| `(JIS)` | Seen on our unit, HHKB Studio JIS `PD-ID120B` rev A4 (hardware log, dumps) |
| `(US)` | Observed by the reference project on its HHKB Studio US `PD-ID100` rev A2, not yet on ours |
| `(stock)` | Read from PFU's stock firmware by disassembly, not observed |
| `(likely)` | Inferred; consistent with everything seen, not tested |
| `(open)` | Unknown; the spec says what to do meanwhile |
| `(decided)` | Our own choice, not a property of the hardware |

- Test vectors marked **unverified** must be checked on hardware before an implementation relies on them.
- Never put a keyboard's serial number, a chip UID, Bluetooth keys or vendor firmware bytes in a spec or a test
  fixture. Checksums, lengths and short fixed fields are fine.

## USB identities of our images

Decided 2026-12-11: `1209:494B` for the diagnostic image, `1209:494C` for the keyboard firmware (pid.codes VID;
`0x49 0x4B` is ASCII `IK`). Requested from pid.codes; free in its registry on 2026-12-11. Never `04fe:*`.

## Deliberate differences from stock (all images)

Decided 2026-12-11 (REENGINEER.md, "Decided"). Every spec that touches these says so.

1. **No automatic output switching.** USB or a Bluetooth profile changes only on an explicit command.
2. **No power saving.** No sleep, idle timeout, auto power-off or low-power mode, including the CPU's own Sleep
   mode (no `WFI`/`WFE` idle).
3. **The power switch is the only off switch.** It is a hardware slide switch; firmware never powers the keyboard down.

## Milestone 1: prober parity

A diagnostic image that installs through PFU's updater, always finds its way back to it, and offers a serial
console with chip info, flash dump, I²C scan and EEPROM read. No keyboard function.

| Spec | Covers | Status |
|---|---|---|
| [image.md](image.md) | image layout at `0x08008400`, vector table, 22-byte trailer, checksums, app record, flash state after install | written 2026-12-11 |
| [platform.md](platform.md) | memory map, RAM reservations, start-up state and order, clocks, reset causes, hand-over to and from PFU's updater | written 2026-12-11 |
| [failsafe.md](failsafe.md) | watchdog, USB-configuration deadline, faults, Esc-at-reset; every path ends in PFU's updater | written 2026-12-11 |
| [console.md](console.md) | USB CDC serial console: transport, line discipline, command set, reply formats | written 2026-12-11 |
| [i2c.md](i2c.md) | the PB9/PB8 bus: open-drain master, clock stretching, recovery, lease, scan, reads | written 2026-12-11 |
| [eeprom.md](eeprom.md) | the 32 KiB EEPROM at `0x54`: addressing, ID page at `0x5C`, write protect, decoded layout | written 2026-12-11 |
| [pins.md](pins.md) | every known pin, its role, confidence, and what milestone 1 may do with it; stock start-up pin order, `PB6` and the nRF52 | written 2026-12-11; `PB6`, start-up order and `PB13` candidates added 2026-12-11 |
| [firmup.md](firmup.md) | host side: finding the keyboard, entering the updater, the `F7`/`F6` protocol, the container | written 2026-12-11 |

## Keyboard features

| Spec | Covers | Status |
|---|---|---|
| [matrix.md](matrix.md) | matrix positions of every key, DIP switches, virtual pad positions, scanning (and how stock scans), debounce, the row-2 (`PB13`) fault | written 2026-12-11; stock scan and row 2 added 2026-12-11 |
| [keymap.md](keymap.md) | 4 layers × 8 × 15, Vial numbering, default keymap, stock translation, storage (open) | written 2026-12-11 |
| [controls.md](controls.md) | custom keycodes: output, Bluetooth, pads on/off, stick sensitivity (10 levels), pointer acceleration | written 2026-12-11 |
| [vial.md](vial.md), [vial.json](vial.json) | Vial definition and protocol for the keyboard firmware | written 2026-12-11 |
| [tide.md](tide.md) | bada-tide v2.1 on the keyboard firmware (ikarosu's protocol, Studio transport) | written 2026-12-11 |
| [stick.md](stick.md) | pointing stick: `PA1` power, PS/2 link and timing, stock's init sequence, packet decode and resync, axis orientation, full scale and top speed, absent-stick handling | written 2026-12-11 |
| [bluetooth.md](bluetooth.md) | the nRF52 on `USART2`: framing, commands and events, acks and retries, `PB6` wake pulse, start-up, slots and the output controls, passkey entry, HID over Bluetooth, battery level, nRF52 emulator model | written 2026-12-11 |
| [power.md](power.md) | VBUS sense (`PC5`), battery measurement (`PD2`/`PA0`), bands and display, staying on with batteries, stock's Shutdown "off"; the power switch is hardware | written 2026-12-11 |

Still to write: USB HID, gesture pads, LEDs, key processing.

## Open decisions for the user

- **Esc held at reset enters the updater** ([failsafe.md](failsafe.md)). Proposed for every image from milestone 1
  on; the reference prober has no key escape. Say if you want a different key, or none in the diagnostic image.
