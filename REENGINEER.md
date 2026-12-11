# Plan: from the reference prober to a clean-room ikarosu-studio

Started 2026-12-11. Same method as [ikarosu's REENGINEER.md](https://github.com/team-mirae/ikarosu/blob/main/REENGINEER.md):
written behaviour specs, then an implementation by people or agents who never read the reference.

## Goal

A keyboard firmware for the HHKB Studio JIS written in this repository, in C, from specs. The reference
(`third_party/hhkb-studio-re`, BSD-3-Clause) is read only by spec writers. What remains third-party in the firmware
is MIT only (TinyUSB, and FreeRTOS if we need an RTOS). No ST CMSIS or HAL/LL code, and no register headers
generated from ST's SVD: registers come from the reference manual RM0394 and the Cortex-M4 manuals.

The first milestone is **prober parity**: a diagnostic image that does what the reference prober does for us today
(installs through PFU's updater, falls back to it on any failure, serial console, chip info, flash dump, I²C scan,
EEPROM read). Keyboard features come after, one at a time.

## Phase 0: reference (done 2026-12-11)

- `third_party/hhkb-studio-re` pinned at `eacafdf`.
- `patches/0001-prober-eeread.patch`: `AT+EEREAD` (2-byte EEPROM address, up to 32 bytes).
- `patches/0002-flasher-match-usage-page.patch`: the flasher matches interfaces by usage page, not PID (this
  unit's application is `04fe:0015`).
- `scripts/build-reference.sh` builds both. Installed and removed once on hardware (docs/hardware-log.md).

## Phase 1: behaviour specs (spec writers only)

Spec writers read the reference source and docs, the dmk Studio notes, and observations from hardware. They write
`docs/spec/`: behaviour, never code. One file per module: purpose; inputs and outputs; state; timing; edge cases;
test vectors. Planned files:

| Spec | Covers |
|---|---|
| `image.md` | image layout at `0x08008400`, app record, the 22-byte trailer, PFU updater checksum and packet protocol |
| `platform.md` | clocks, vector table, RAM layout, reset causes, bootloader handoff (RAM magic words, reset) |
| `failsafe.md` | watchdog, USB-enumeration timeout, fault handling: every path ends in PFU's updater |
| `console.md` | the diagnostic serial console: commands, replies, flow control (ours to design; reference as a guide) |
| `i2c.md` | the PB9/PB8 bus: bit-banged master, clock stretching by sleeping pads, bus recovery, scan |
| `eeprom.md` | the 32 KiB EEPROM at `0x54`: addressing, write protect (PB7), and its layout as far as we decode it |
| `pins.md` | every pin we know: matrix, DIP, LEDs, battery, VBUS, Bluetooth UART, pointing stick, gesture-pad interrupts |
| `firmup.md` | host side: `0B 02` entry and the `F7` updater protocol, for our own macOS flasher |

Later specs (keyboard features): matrix scan, keymap and layers, USB HID, Bluetooth link, pointing stick, gesture
pads, LEDs, power.

2026-12-11: the eight milestone-1 specs are written ([docs/spec/README.md](docs/spec/README.md)). Their test vectors
marked unverified still need hardware runs.

## Phase 2: clean-room implementation (implementers only)

- Implementers read only `docs/spec/`, this repository's own code, RM0394, ARM manuals and the TinyUSB/FreeRTOS
  APIs. They never read `third_party/hhkb-studio-re`, `patches/`, `tools/pack_elf.py` or the reference repository.
  With agents: a fresh agent per module whose brief forbids those paths. Spec writers and implementers never share
  an agent or a context. (The session that set up this repository read the reference: it may write specs, not
  implementation.)
- Layout: `firmware/` (`platform/`, `console/`, `i2c/`, …), own build (CMake or Make), `arm-none-eabi-gcc`.
- Host tools in the clean room too: an image packer and a macOS flasher, from `image.md` and `firmup.md`.

## Phase 3: equivalence and hardware rollout

- Host tests against captured reference behaviour (console transcripts, dumps), not against its code.
- On hardware: one feature per flash, the user's checks after each, every install in docs/hardware-log.md.
- Every image must reach PFU's updater on its own if it fails (CAUTION.md, way back 3) before it goes on a keyboard.

## Decided

- 2026-12-11: language C; repository public on team-mirae; MIT.
- 2026-12-11, behaviour (deliberate differences from stock, in line with ikarosu):
  - **No automatic output switching.** The output (USB or a Bluetooth profile) changes only on an explicit command.
    Unplugging USB does not fall back to Bluetooth; plugging it in does not switch to USB.
  - **No power saving.** No sleep, idle timeout, auto power-off or low-power modes.
  - **The power button is the only off switch.**
- 2026-12-11, keymap storage: stock's own settings block 1 in the EEPROM, in stock numbering, shared with stock;
  our control settings in a small record at EEPROM `0x3C00` (docs/spec/keymap.md).
- 2026-12-11, DIP switches as in ikarosu: SW1 bypasses the A S D F presence chord, SW2 enables diagnostics (the
  serial console), SW6 at start-up enters PFU's updater. SW3–SW5 unused.
- 2026-12-11, USB identity: `1209:494B` for the diagnostic image, `1209:494C` for the keyboard firmware (pid.codes
  VID `0x1209`; to be requested there). Never PFU's `04fe:*`.
- 2026-12-11, keymap: four profiles selected with Fn2 (middle thumb) + 1–4; profile 1 has the Mac-mode bottom row
  of keymap.md (Fn, 半角/全角, Option, Command, 英数, Space, かな, カタカナ, Option, Fn, arrows), profile 2 a PC
  bottom row with natural scrolling and pointing on, profiles 3 and 4 copy profile 1. No Windows/Mac "mode";
  other layouts are made by remapping (Vial, or the ikarosu-studio CLI or app, later).
- 2026-12-11: ANSI compatibility mode (ikarosu's, entered and left with Fn2 + right Shift or a profile key),
  natural scrolling/pointing options, and bada-tide v2.1 in the keyboard firmware; pairing keys and the selected
  profile in RAM only until EEPROM writes are allowed.

## Open decisions for the user

- Row 2 (`PB13`) reads low on the board, so every home-row key brings its column. Stock frees the line at
  start-up; which pin does it is open. Proposed: one test build per candidate, in the order of
  [docs/spec/pins.md](docs/spec/pins.md#what-stock-sets-up-before-the-first-scan) (`PA13` low first), each with the
  user's OK. If none frees it: accept the decoding workaround in
  [docs/spec/matrix.md](docs/spec/matrix.md#row-2-pb13-held-low) (an extra scan slot with no row driven)?
- Esc held at reset enters the updater in every image (proposed in [docs/spec/failsafe.md](docs/spec/failsafe.md)).
