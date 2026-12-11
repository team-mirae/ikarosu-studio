# Vial

## Purpose

Let Vial (vial.rocks and the Vial desktop app) show the HHKB Studio JIS and edit its keymap. The keyboard
definition is [vial.json](vial.json), part of this spec: the firmware embeds it as it is.

## The definition ([vial.json](vial.json))

- Name `HHKB Studio (JIS)`, `vendorId` `0x1209`, `productId` `0x494C` (our keyboard firmware's USB ID), no
  lighting, matrix 8 rows × 15 columns.
- Layout: the HHKB Professional HYBRID JIS key layout (69 keys, same geometry as ikarosu's Vial definition) with
  matrix positions from [matrix.md](matrix.md), plus:
  - the three thumb buttons, centred under the space bar: (5,4), (5,5), (5,6);
  - the four gesture pads, two virtual keys each, drawn where the pads are: Side Left at the left edge (7,3) /
    (7,4), Side Right at the right edge (7,11) / (7,12), Front Left (6,11) / (6,12) and Front Right (5,11) / (5,12)
    below the bottom row;
  - the pointing stick as a decal (drawn, not a key) between G, H and B.
- 80 keys in all. Phantom, unused and DIP-switch positions are not shown.
- 40 custom keycodes, `0x7E00`–`0x7E27`, defined in [controls.md](controls.md); their order in the file is their
  code.
- Which pad sends which pair, and which key of a pair is which direction, follows stock's pad positions as far as
  we know them `(unverified: swipe each pad under stock firmware with a key tester to confirm)`. If stock differs,
  the pad driver changes, not this file, so imported stock keymaps keep working.

Any change to the layout or the custom keycodes changes the file; the firmware must then be rebuilt with it.

## Transport and protocol

- Raw HID interface of the keyboard firmware: usage page `0xFF60`, usage `0x61`, 32-byte input and output reports,
  no report ID (the same interface stock uses for its vendor commands).
- VIA protocol 9 and Vial protocol 6, the versions current Vial accepts. The command set follows ikarosu's Vial
  spec (team-mirae/ikarosu, `docs/spec`), adjusted for this board:
  - layer count 4; matrix 8 × 15, so keymap buffer entry `n` is layer `n / 120`, row `(n mod 120) / 15`, column
    `n mod 15`;
  - get/set keycode and buffer cover all 120 positions per layer; writes to positions that are not in the
    definition are ignored and read back as stored;
  - keycodes go over the wire in Vial numbering, which is also our stored numbering ([keymap.md](keymap.md)): no
    translation;
  - no lighting, no encoders, no QMK settings in the first version; combos, macros and tap dance later.
- **Definition:** the firmware serves vial.json compressed with LZMA in the xz container, as Vial requires, through
  Vial's "get size" and "get definition page" commands (32-byte pages, the last padded).
- **Keyboard ID:** `c5 ff 30 ed 58 20 a5 4b` (8 random bytes, generated 2026-12-11) `(decided)`. Vial uses it to
  recognise the keyboard; it never changes.
- **Unlock:** Vial's unlock needs A, S, D and F held together, (2,1), (2,2), (2,3), (2,4), the same chord as ikarosu
  `(decided)`. Every write (keymap, controls, bootloader jump) needs the keyboard unlocked.
- **Bootloader jump (`0x0B`):** while unlocked, enters PFU's updater ([platform.md](platform.md)), so the stock
  route back (`0B 02`, CAUTION.md way back 1) also works from our firmware, behind the chord. While locked it is
  refused.

## Test vectors

1. vial.json parses; matrix `8 × 15`; 80 keys with a `row,col` label plus one decal; every label is a position in
   [matrix.md](matrix.md) or a virtual position; no position appears twice.
2. `customKeycodes` has 40 entries; entry 0 is `Output USB`, entry 25 `Stick faster`, entry 39 `Accel toggle`.
3. Get protocol version (`0x01`) → `00 09`. Vial get keyboard id (`FE 00`) → `06 00 00 00` then
   `c5 ff 30 ed 58 20 a5 4b`. Get layer count (`0x11`) → `04`.
4. Get keycode (`0x04`) layer 0, row 4, column 0 → `52 21` with the default keymap.
5. Locked: set keycode → refused, keymap unchanged; bootloader jump → refused, keyboard stays up.
