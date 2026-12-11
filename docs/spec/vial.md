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
  - the pointing stick between G, H and B as a small key, (7,7): its tap ([stick.md](stick.md)), mappable
    `(decided 2026-12-11, user; was a decal)`.
- 81 keys in all. Phantom, unused and DIP-switch positions are not shown.
- 52 custom keycodes, `0x7E00`–`0x7E33`, defined in [controls.md](controls.md); their order in the file is their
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
  - keycodes go over the wire in Vial numbering, the firmware's working numbering, and are stored that way
    ([keymap.md](keymap.md#storage));
  - **Vial edits the active profile** (the one selected with Fn2 + 1–4) `(decided 2026-12-11, user)`: four layers,
    as Vial expects. To edit another profile, select it and reconnect Vial;
  - the switch-matrix query (`02 03`) is refused (`FF`), as in ikarosu: no key logging over raw HID;
  - keymap reset (`06`) returns the active profile to its built-in contents; EEPROM reset (`0A`) returns all four;
  - no lighting, no encoders, no QMK settings in the first version; combos, macros and tap dance later.
- **Definition:** the firmware serves vial.json, re-serialised as compact JSON, compressed with LZMA in the "alone"
  (`.lzma`) format, as ikarosu ships it (Vial and vial.rocks both read it; Python
  `lzma.compress(data, format=lzma.FORMAT_ALONE)`), through Vial's "get size" and "get definition page" commands
  (32-byte pages, the last padded with `FF`).
- **USB serial string:** `vial:f64c2b3c`, the magic by which Vial recognises a Vial keyboard (as ikarosu); the
  keyboard firmware does not expose the chip UID there.
- **Keyboard ID:** `c5 ff 30 ed 58 20 a5 4b` (8 random bytes, generated 2026-12-11) `(decided)`. Vial uses it to
  recognise the keyboard; it never changes.
- **Unlock and writes:** gated by the presence chord below. Every write (keymap, controls, bootloader jump) needs
  Vial unlocked; Vial's unlock status lists A, S, D, F as the unlock keys.
- **Bootloader jump (`0x0B`):** a critical write (below); then enters PFU's updater ([platform.md](platform.md)), so
  the stock route back (`0B 02`, CAUTION.md way back 1) also works from our firmware, behind the chord.

## Presence chord

ikarosu's convention (team-mirae/ikarosu, `docs/presence.md`) `(decided)`:

- **The chord:** A, S, D and F, (2,1)–(2,4), held together with every other key released, for 2 s. The keys still
  type while held.
- A gated request that arrives without a grant is refused and recorded as pending for 15 s. Holding the chord grants
  it for 10 s; the same request sent again in that window goes through, once. For Vial the chord unlocks at once.
- Vial stays unlocked until 10 minutes pass without a write, until Vial's Lock, or until the keyboard resets.
- **Critical writes** need a fresh chord even while unlocked (after it, critical writes are accepted for 10 s): a
  key whose old or new keycode is a layer key or a custom keycode ([controls.md](controls.md)) or system power,
  keymap reset, and the bootloader jump.
- **DIP SW1 ON** grants every chord request at once, read at each request ([matrix.md](matrix.md#dip-switches)).
- A second, different request while one is pending or granted refuses both for 15 s.
- **Status LEDs** `(decided 2026-12-11, user; after ikarosu's presence.md)`, on all four status LEDs together:
  - request pending: blue, blinking 1 Hz (500 ms on, 500 ms off);
  - exactly A S D F held while a request is pending: blue, steady;
  - granted (the 10 s window): blue, blinking 2 Hz (250 ms on, 250 ms off);
  - conflicting requests refused (15 s): red, blinking 2 Hz (ikarosu's orange needs PWM on the colour lines; red
    until the LED spec adds it).
  - These override ANSI mode's pattern while they last; the conflict pattern overrides everything.

## Test vectors

1. vial.json parses; matrix `8 × 15`; 81 keys with a `row,col` label, no decal; every label is a position in
   [matrix.md](matrix.md) or a virtual position; no position appears twice.
2. `customKeycodes` has 52 entries; entry 0 is `Output USB`, entry 25 `Stick faster`, entry 39 `Accel toggle`,
   entry 40 `Pair`, entry 41 `Profile 1`, entry 45 `ANSI mode`, entry 51 `Natural pointing toggle`.
3. Get protocol version (`0x01`) → `00 09`. Vial get keyboard id (`FE 00`) → `06 00 00 00` then
   `c5 ff 30 ed 58 20 a5 4b`. Get layer count (`0x11`) → `04`.
4. Get keycode (`0x04`) layer 0, row 4, column 0 → `52 21` with the default keymap.
5. Locked, SW1 OFF: set keycode → refused, keymap unchanged; bootloader jump → refused, keyboard stays up.
6. SW1 ON: the same requests go through without the chord.
