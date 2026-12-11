# Keymap and layers

## Purpose

What each matrix position ([matrix.md](matrix.md)) does: four layers of 16-bit keycodes, the default keymap, how
the stock keymap maps onto ours, and where the keymap lives. Vial reads and edits it ([vial.md](vial.md)).

## Shape

- 4 layers × 8 rows × 15 columns = 120 entries per layer, the same shape as stock's keymap in the EEPROM
  ([eeprom.md](eeprom.md)). Layer 0 is the base; higher layers are reached through layer keys.
- Entries are 16-bit keycodes in **Vial/VIA numbering** (QMK's numbering since 2022, the one Vial speaks) `(decided)`.
  Codes the firmware does not implement do nothing.
- Every position has an entry, including phantom, unused and DIP-switch positions; only key and virtual positions
  ever act.
- Layer behaviour (momentary layer keys, transparency, which layer a held key's release uses) follows QMK semantics
  and is detailed in the key-processing spec (later). The default keymap uses: `0x0001` transparent, `0x0000` no
  key, basic HID usages, `0x52 2n` momentary layer `n`, `0x0329` (Ctrl+Shift+Esc), `0x0450`/`0x044F` (Alt+←/→),
  consumer and system codes `0x00A5`–`0x00B0` and mouse codes `0x00D1`–`0x00DC`. Our custom codes `0x7E00`–`0x7E33` ([controls.md](controls.md)): only the Control and Fn2 layers
  uses them by default.

## Stock numbering → ours

Stock stores QMK codes of an older generation, big-endian. Translation, used to derive the default keymap and to
import a stock keymap:

| Stock | Ours |
|---|---|
| `0x0000`–`0x00EF` (none, transparent, basic, consumer, system) | same value |
| `0x00F0`–`0x00F8` (mouse move, buttons 1–5) | `0x00CD`–`0x00D5` |
| `0x00F9`–`0x00FC` (wheel up, down, left, right) | `0x00D9`–`0x00DC` |
| `0x0100`–`0x1FFF` (key with modifiers) | same value |
| `0x510n` (momentary layer `n`) | `0x522n` |
| `0x5F00`–`0x5FBF` (PFU's own codes: Bluetooth, profiles, pads; meanings unknown) | no equivalent (`0x0000`) |
| `0x5FC0`–`0x5FF3` (our custom codes, stored by our firmware) | `0x7E00`–`0x7E33` |
| anything else | `0x0000` |

## Default keymap

Layers 0 and 1 are stock's first settings block (Windows layout) translated, with the thumb buttons set to left
button / Scroll / right button, both Fn keys on layer 1, and Ctrl on the Fn layer reaching layer 3, as in ikarosu
`(decided)`. Layer 3 is the **Control layer**: Fn+Ctrl+1–4 select Bluetooth profile 1–4, Fn+Ctrl+0 selects USB,
Fn+Q (layer 1) pairs the current Bluetooth profile, as in ikarosu ([controls.md](controls.md)) `(decided 2026-12-11,
user: ikarosu's key; was Fn+Ctrl+Q)`. Layer 2 is the **Scroll layer**: transparent everywhere; while it
is active the pointing stick scrolls instead of moving the pointer ([controls.md](controls.md#scroll-layer))
`(decided)`. Hex, row by row, columns 0–14.

**Bottom row: Mac mode** `(decided 2026-12-11, user)`. Left to right: Fn, 半角/全角, ◇ = Option (`0x00E2`), Alt =
Command (`0x00E3`), 英数, Space, かな, カタカナ (PC katakana, `0x0088`), Alt = right Option (`0x00E6`), Fn, ←, ↓, →.
This differs from both stock blocks: stock's block 1 has ◇ = GUI and Alt = Alt (Windows), and HHKB's own Mac mode
is not the model. Layer 1 has the same modifiers in the same places.

**Profiles** `(decided 2026-12-11, user)`: four profiles, each a complete keymap (four layers). Fn2 (the middle
thumb, layer 2) + 1, 2, 3, 4 selects profile 1–4 (custom codes `Profile 1`–`Profile 4`). There is no Windows/Mac
"mode": a profile is just a keymap, and anyone who wants a different layout remaps it (Vial, or the ikarosu-studio
CLI or app, later). Built-in contents:

- **Profile 1** (selected at start-up): the tables below.
- **Profile 2:** profile 1 with a PC bottom row on layers 0 and 1: ◇ = Win (`0x00E3`), Alt = Alt (`0x00E2`), 英数 →
  無変換 (`0x008B`), かな → 変換 (`0x008A`); カタカナ (`0x0088`) and right Alt (`0x00E6`) as in profile 1. On layer 2, 無変換 and
  変換 are mouse buttons 4 and 5 (`0x00D4`, `0x00D5`) instead of Cmd+[ and Cmd+]. Natural
  scrolling and natural pointing start ON in profile 2 (reversed from profile 1; [controls.md](controls.md)).
- **Profiles 3 and 4:** copies of profile 1.

Which profile is selected is kept in RAM only for now (start-up selects profile 1) until EEPROM writes are allowed
([eeprom.md](eeprom.md)).

Layer 0 (base). Fn = `MO(1)` at (4,0) and right Fn = `MO(1)` at (4,10); thumbs: left = mouse button 1 (`0x00D1`),
middle = `MO(2)` (Scroll), right = mouse button 2 (`0x00D2`), the same on every layer; pad positions as stock (↑↓ (5,11)/(5,12), ←→ (6,11)/(6,12), wheel ←→ (7,3)/(7,4), wheel ↑↓
(7,11)/(7,12)); the pointing stick's tap at (7,7) does nothing here; it is middle click with Fn2 (layer 2) `(decided 2026-12-11,
user)`:

```
r0  0029 001e 001f 0020 0021 0022 0023 0024 0025 0026 0027 002d 002e 004c 002a
r1  002b 0014 001a 0008 0015 0017 001c 0018 000c 0012 0013 002f 0030 0000 0089
r2  00e0 0004 0016 0007 0009 000a 000b 000d 000e 000f 0033 0034 0032 0000 0028
r3  00e1 001d 001b 0006 0019 0005 0011 0010 0036 0037 0038 0087 0052 00e5 0000
r4  5221 0035 00e2 00e3 0091 002c 0090 0088 0000 00e6 5221 0050 0051 004f 0000
r5  0000 0000 0000 0000 00d1 5222 00d2 0000 0000 0000 0000 0052 0051 0000 0000
r6  0000 0000 0000 0000 0000 0000 0000 0000 0000 0000 0000 0050 004f 0000 0000
r7  0000 0000 0000 00db 00dc 0000 0000 0000 0000 0000 0000 00d9 00da 0000 0000
```

Layer 1 (Fn): F-keys, BS ↔ Delete swapped, navigation on the right, volume and eject on A–F, play/pause at P
(`0x00AE`) and keyboard power at Esc (`0x0066`) as in ikarosu's Fn layer `(decided 2026-12-11, user: ikarosu's
conventions, not HHKB's)`,
Ctrl = `MO(3)` (so Ctrl+arrow-style combinations under Fn are not available, as in ikarosu):

```
r0  0066 003a 003b 003c 003d 003e 003f 0040 0041 0042 0043 0044 0045 002a 004c
r1  0039 7e28 0001 0001 0001 0001 0001 0001 0046 0047 00ae 0052 0001 0001 0049
r2  5223 00aa 00a9 00a8 00b0 0001 0055 0054 004a 004b 0050 004f 0001 0001 0058
r3  0001 0001 0001 0001 0001 0001 0057 0056 004d 004e 0051 0001 00e5 0001 0001
r4  0001 0035 00e2 00e3 0091 0001 0090 0088 0001 00e6 0000 004c 00e7 00e4 0001
r5  0000 0000 0000 0000 00d1 5222 00d2 0000 0000 0000 0000 0052 0051 0000 0000
r6  0000 0000 0000 0000 0000 0000 0000 0000 0000 0000 0000 0050 004f 0000 0000
r7  0000 0000 0000 00db 00dc 0000 0000 0000 0000 0000 0000 00d9 00da 0000 0000
```

Layer 2 (Fn2: Scroll, middle thumb held): 1–4 = Profile 1–4 (`0x7E29`–`0x7E2C`), right Shift = ANSI mode
(`0x7E2D`, [controls.md](controls.md#ansi-compatibility-mode)), stick tap (7,7) = mouse button 3 (middle,
`0x00D3`, `(decided 2026-12-11, user)`), 英数 = Cmd+[ (`0x0830`) and かな = Cmd+] (`0x0832`), browser-style back
and forward on macOS; `[` and `]` are the JIS positions (`0x30`, `0x32`), as the base layer sends them
`(decided 2026-12-11, user)`. Profile 2 has mouse button 4 (`0x00D4`) at 無変換 and button 5 (`0x00D5`) at 変換
instead `(decided 2026-12-11, user)`. Every other key transparent, so it types as on the layer below:

```
r0  0001 7e29 7e2a 7e2b 7e2c 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001
r1  0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001
r2  0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001
r3  0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 7e2d 0001
r4  0001 0001 0001 0001 0830 0001 0832 0001 0001 0001 0001 0001 0001 0001 0001
r5  0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001
r6  0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001
r7  0001 0001 0001 0001 0001 0001 0001 00d3 0001 0001 0001 0001 0001 0001 0001
```

Layer 3 (Control, Fn+Ctrl held): transparent except 1–4 (`0x7E01`–`0x7E04`) and 0 (`0x7E00`); Q is transparent, so
Fn+Ctrl+Q reaches the Fn layer's Pair:

```
r0  0001 7e01 7e02 7e03 7e04 0001 0001 0001 0001 0001 7e00 0001 0001 0001 0001
r1  0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001
r2  0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001
r3  0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001
r4  0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001
r5  0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001
r6  0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001
r7  0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001 0001
```

Stock's right-Fn layer is not kept: its keys repeat layer 1. Stock's other three settings blocks (a Mac-style block with ◇ and Alt swapped, and two more) are not defaults;
the import below can take any of them.

## Import from stock

On request (console `AT+KEYMAPIMPORT=<block 1–4>`, later), read that block's keymap from the EEPROM
([eeprom.md](eeprom.md)), translate it with the table above, and replace our keymap with it. Reading only: the
EEPROM is not changed.

## Storage `(decided 2026-12-11, user: our own area)`

The four profiles live in the EEPROM's blank area, **not** in stock's settings blocks: stock's four keymaps
(`0x0000`–`0x3BFF`) are never written, so going back to stock finds them as they were, and there is no stock
numbering, translation or factory-keymap question.

- **Layout** ([eeprom.md](eeprom.md)): two slots per profile (A/B), 976 bytes each, from `0x3C10`; slot `s` (profile
  `s / 2`) at `0x3C10 + 976 s`, the last ending at `0x5A8F`. A slot is a 16-byte header, `49 4b 50 31` (`IKP1`),
  profile number, format `1`, `00 00`, generation (32-bit little-endian), CRC-32 of the data (zlib's, little-endian),
  then the data: 4 layers × 8 rows × 15 columns, 16-bit big-endian keycodes in Vial numbering.
- **Load at start-up:** for each profile, the slot with a good header and CRC and the newer generation (compared
  modulo 2³²) replaces the built-in profile; with no good slot the built-in profile stays. A blank EEPROM area
  means every profile is the built-in one.
- **Save:** 500 ms after the last Vial change to a profile, write its **older** slot: first clear its magic, then the
  data, then the header with the next generation; read it back and compare. A save cut off at any point leaves
  the newer slot, the previous copy, in charge. Chunks of at most 16 bytes, never crossing a 16-byte boundary
  ([eeprom.md](eeprom.md#writing-keyboard-firmware-only)).
- **Control settings** ([controls.md](controls.md)): a 16-byte record at `0x3C00` (unchanged): `49 4b 53 31`
  (`IKS1`), pad flags (bit 0 Side Left … bit 3 Side Right), stick level, acceleration flag, natural scrolling
  (bit `p` = profile `p + 1`), natural pointing (same bits), 6 zero bytes, then an 8-bit sum of the first 15 bytes
  `(decided 2026-12-11, user: natural options remembered per profile)`. Missing or bad record → defaults, no write
  until a setting changes.
- **Before the first write ever:** two fresh full EEPROM dumps that match, kept outside the repository, and the
  user's OK (CAUTION.md). Both given 2026-12-11; saving is on from that build.
- A save takes about 1.2 s (62 chunks at the bus's 50 kHz, each with its write cycle and read-back); key reports
  wait during it. Saves only follow Vial edits, so this is not during typing.
- **Fn layer changed 2026-12-11** (P `0048` → `00AE`, Esc `00A5` → `0066`): on load, a stored profile whose layer-1
  P or Esc still holds the old built-in value gets the new one (only where it still holds it).
- **Pair moved to Fn+Q 2026-12-11** (layer 1 (1,1) `0001` → `7E28`, layer 3 (1,1) `7E28` → `0001`): on load, a
  stored profile still holding the old value at either place gets the new one there.
- **Fn2 bottom row changed 2026-12-11** (layer 2 (4,4) and (4,6), `0001` → the profile's new built-in values):
  on load, a stored profile still holding `0001` there gets them.
- **Stick tap position (7,7), added 2026-12-11:** it was not in the Vial definition before, so no stored profile can
  hold a user's choice there. On load, a stored profile whose (7,7) still holds the old built-in values (`0000`
  on layers 0 and 1, `0001` on layers 2 and 3) gets the new built-in values there; the slot itself is rewritten only
  with the next save.
- **Import from stock** (above) reads a stock block and replaces one profile; that profile is then saved here.

## Test vectors

1. Default layer 0, (0,0) → `0x0029` (Esc); (4,0) and (4,10) → `0x5221`; (5,5) → `0x5222`; (7,11) → `0x00D9`.
2. Translation: stock `0x5103` → `0x5223`; `0x00F4` → `0x00D1`; `0x00FB` → `0x00DB`; `0x0450` → `0x0450`;
   `0x5FA4` → `0x0000`.
3. With layer 2 held (middle thumb), A → transparent → `0x0004`; the stick scrolls.
4. (5,6) on every layer → `0x00D2` (right button); stock's `0x00F6` there is replaced.
5. Fn+Ctrl+2: layer 1 (2,0) → `0x5223`, layer 3 (0,2) → `0x7E02` (BT 2). Fn+Q → `0x7E28`; Fn+Ctrl+Q → `0x7E28` too (layer 3 transparent there). Fn+Ctrl+W →
   transparent → layer 1's (1,2) → `0x0001` → layer 0 → W.
