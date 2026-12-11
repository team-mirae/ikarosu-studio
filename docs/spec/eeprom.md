# Settings EEPROM at 0x54

## Purpose

How to read the external EEPROM that holds the keyboard's settings (keymaps and more), and what we know of its
layout. Milestone 1 only reads it (`AT+EEREAD`). Writing comes in a later spec, and only with the user's OK and a
fresh dump (CAUTION.md).

## Part

- U5 on the main PCB, 8-pin MSOP marked `WB / 2256-?LP / 2403` `(JIS, photo)`; maker Westberry, part WB24C256 `(likely; see "Identified" below)`.
- On the pad bus ([i2c.md](i2c.md)), 7-bit address `0x54` `(JIS)`.
- 32 KiB with 2-byte memory addresses `(JIS)`: a sequential read of 64 KiB returned the same 32 KiB twice, so
  address bit 15 is ignored and reads wrap from `0x7FFF` to `0x0000`.
- A second device answers at `0x5C` `(JIS)`: the part's Identification Page (device-type code `1011` with the same
  chip-enable bits as `0x54`; see "Identified" below). On such parts a lock command makes
  the identification page read-only for ever. Nothing may ever write to `0x5C`.
- Write protect on `PB7` `(stock: driven low around page writes)`. The datasheet makes WP active high; the board
  pulls it high `(JIS)`, so the part is read-only unless `PB7` is driven low.

### Identified: Westberry WB24C256 `(likely; JIS marking, public datasheet)`

The top marking `WB / 2256-?LP / 2403` matches Westberry Technology's marking scheme for the **WB24C256**, a
256-Kbit I²C EEPROM: `WB`, then `2256-<package><Pb><grade>` (`2` = 24C family, `256` = 256 Kbit, `L` = Pb-free,
`P` = −40 to +105 °C), then year and week of moulding (`2403` = 2024, week 3). The package letter on our part is
unread, and Rev. 1.6 lists TSSOP, SOP and UDFN only, not MSOP; everything else in the marking fits, and so do the
32 KiB size and the second device at `0x5C`. Source: *WB24C256 datasheet*,
Rev. 1.6, Westberry Tech., July 2021, section 10 (westberrytech.com). Facts from that datasheet, by section:

- **Organisation (1):** 512 pages of 64 bytes (32,768 bytes), plus a 64-byte Identification Page and a
  factory-programmed, read-only 128-bit Unique ID.
- **Addressing (4):** device type `1010` + E2 E1 E0 for the array, `1011` + E2 E1 E0 for the Identification Page,
  its lock and the Unique ID. E0–E2 are internally pulled down if floating. Our `0x54` / `0x5C` mean E2 = 1,
  E1 = E0 = 0 on this board.
- **Page write (5.1.2):** up to 64 bytes; the address increments in the low 6 bits only, so a write that passes the
  end of a 64-byte page wraps to that page's start and overwrites it. Writes start on the STOP after a whole data
  byte; a STOP anywhere else starts nothing.
- **Write cycle (5.1.3, 6.3):** tWR 3 ms maximum; the device ignores all inputs during it. **ACK polling (5.1.4)** is
  supported: an address-only transfer is NACKed until the cycle ends.
- **WP pin (pin description, 3.7):** high = the whole array (and the Identification Page) is read-only; low = writes
  enabled; **floating = internally pulled down = writes enabled**. With WP high, the device and word address bytes
  are ACKed and data bytes are NACKed.
- **Lock Identification Page (5.1.6), never to be sent:** device type `1011`, word address bits A11:A9 = `010`
  (the first address byte matching `xxxx010x`), and a data byte with bit 1 set; it locks the Identification Page
  permanently. Writes to `0x5C` of any kind are forbidden for our firmware, which makes this impossible.
- **Read Lock Status (5.2.5)** is itself a truncated write to `0x5C`; not used.
- **Sequential read (5.2.3):** wraps from the last byte of the array to the first.
- **Reliability (6.5):** 2,000,000 write cycles (page mode, 25 °C), 200 years retention.

On JIS, `PB7` as an input with no pull reads **high** `(JIS, 2026-12-11)`: the board pulls WP high, so the EEPROM
is write-protected unless the firmware drives `PB7` low, and writes with `PB7` low succeed.

## Reading

Random (and sequential) read: START, `0x54` + write, address high byte, address low byte, repeated START, `0x54` +
read, `n` bytes (ACK all but the last, NACK the last), STOP. The address write is never followed by STOP or data, so
no write cycle starts. Bus rules (open-drain, stretch, recovery, lease) are in [i2c.md](i2c.md).

### `AT+EEREAD=PB9,PB8,<addr>,<off>,<n>`

- `addr` hex `< 0x80` (`54` for the EEPROM), `off` hex `0x0000`–`0xFFFF`, `n` hex 1–32. Out of range → usage
  error, nothing driven.
- Lease and idle check as for every bus command; `T_op` = 1,211 + 2n ms.
- Success: `+EE: addr=0x<2 hex> off=0x<4 hex> data=<2n hex>`, `OK`.
- NACK of either address phase → `ERROR: no ack`. Stretch past 1 s or overrun → `ERROR: bus timeout`.
- `off` is sent as given; the part ignores bit 15.

### Full dump (host procedure)

32 KiB = 1,024 reads of 32 bytes. Take a lease of at least 10 s and renew it before it runs low; retry a failed
chunk up to 3 times; read the whole part twice and compare. Our unit gave identical dumps `(JIS)`. The dump contains
the serial number: it lives outside the repository.

## Writing (keyboard firmware only)

Not in milestone 1. Used for our settings record at `0x3C00` and the profile slots `0x3C10`–`0x5A8F`
([keymap.md](keymap.md#storage)); nothing else is ever written: never stock's blocks `0x0000`–`0x3BFF`, never
`0x7F58`–`0x7FFF` and never `0x5C`.

- Before the first write on a unit: a fresh full dump and the user's OK (CAUTION.md).
- Write in chunks of at most 16 bytes that do not cross a 16-byte boundary. The datasheet's page is 64 bytes, so
  16 bytes is safe even if the part were misidentified with a smaller page; a write past a page's end would wrap
  and overwrite that page's start.
- Write protect on `PB7`: low = writable (stock drives it low around writes; the datasheet's WP is active high).
  Drive it low (push-pull) from before the write until its write cycle has ended; otherwise an input with no pull
  (from start-up on), so `AT+GPIO` shows the level the board gives it `(decided 2026-12-11)`. Whether `PB7` reaches WP directly is `(open)`; a chunk whose data
  bytes are NACKed means WP is high, and the save stops.
- After each chunk, poll `0x54` with address-only transfers until it acknowledges (write cycle), at most 10 ms;
  then read the chunk back and compare. A mismatch or timeout stops all further writes until the next start and is
  reported on the console.
- Writes go through the same bus rules and lease as reads ([i2c.md](i2c.md)). The keyboard firmware saves only
  while the console holds no lease.
- **Guards in the write function itself** `(decided 2026-12-11)`: device `0x54` is a constant (no write can address
  `0x5C`); offsets `0x3C00`–`0x5A8F` only; 1–16 bytes inside one 16-byte block. Anything else is refused before the
  bus is touched. A data byte not acknowledged (write protect high), a write cycle longer than 10 ms, a bus error or
  a read-back mismatch stops all writes until the next start.
- **First write on the JIS unit** `(user's OK 2026-12-11)`, after two identical full dumps (kept outside the
  repository).

## Layout (stock JIS B2.09 data, one unit)

Decoded from one dump `(JIS)`; meaning of fields is `(likely)` unless marked.

| Range | Contents |
|---|---|
| `0x0000`–`0x0EFF` | settings block 1 |
| `0x0F00`–`0x1DFF` | settings block 2 |
| `0x1E00`–`0x2CFF` | settings block 3 |
| `0x2D00`–`0x3BFF` | settings block 4 |
| `0x3C00`–`0x7F57` | zero on stock; our firmware uses `0x3C00`–`0x5A8F` (settings record, profile slots, [keymap.md](keymap.md#storage)) |
| `0x7F58`–`0x7F59` | stock's Bluetooth slot-recency word, 16-bit little-endian, one nibble per slot, low nibble = the slot connected most recently; `0x4321` after stock clears all bonds `(stock)`. Our unit: `14 32` (slot 4 last, then 1, 2, 3) `(JIS)`. Never written by us |
| `0x7F5A`–`0x7F7F` | zero |
| `0x7F80`–`0x7FC7` | factory identity block: the model string `PD-ID120B`, the firmware version string `B209`, the revision `A4`, other short strings **including the serial number**, a few bytes. Never quote it, log it to a shared place, commit it or put it in a fixture |
| `0x7FC8`–`0x7FFF` | `0xFF` |

The four blocks are probably the four keymap profiles stock offers (its strings mention profiles) `(likely)`.

**Bluetooth pairing data is not in the EEPROM.** Bonds and keys live in the nRF52's own flash
([bluetooth.md](bluetooth.md#where-pairing-data-lives)); the STM32 never hands any to the nRF52. Stock keeps only
the two Bluetooth items above here.

### One settings block (`0xF00` bytes)

| Offset | Contents |
|---|---|
| `+0x00`–`+0x35` | header, 54 bytes. In all four blocks `+0x23`–`+0x25` = `25 12 05`. Block 1 alone also has `+0x00`–`+0x01` = `e9 fe`, `+0x07` = `ff`, `+0x13` = `08`, `+0x29`–`+0x2A` = `03 0a`; maybe global settings or a validity mark kept in block 1 `(open)`. No checksum found (8- and 16-bit sums tried) `(open)`. In block 1, `+0x13`–`+0x16` is stock's keyboard-settings word (32-bit little-endian): bits 0–2 = the output selected when stock last saved, 0 USB, 1–4 Bluetooth slot `(stock)`; bits 3–5 and above `(open)`. Our unit: `08` = USB `(JIS)` |
| `+0x36`–`+0x3F5` | keymap: 4 layers × 8 rows × 15 columns × 2 bytes |
| `+0x3F6`–`+0xEFF` | zero |

Keymap entry for layer `L`, row `r`, column `c`: offset `+0x36 + L × 0xF0 + (r × 15 + c) × 2`, a 16-bit
**big-endian** keycode. Rows and columns are the matrix positions of [pins.md](pins.md); row 7 and some positions
of rows 5 and 6 are virtual (gesture-pad actions).

Keycodes are QMK's 16-bit codes of stock's QMK generation `(likely)`:

| Code | Meaning |
|---|---|
| `0x0000` | no key |
| `0x0001` | transparent (falls through to the layer below) |
| `0x0004`–`0x00E7` | the HID keyboard usage of the same number (`0x29` Esc, `0x87` International1 `ろ`, `0x88` International2 `かな`, `0x89` International3 `¥`, `0x90` LANG1, `0x91` LANG2, `0xE0`–`0xE7` modifiers) |
| `0x00A5` | system power (on layer 1 at Esc's position) |
| `0x00F4`, `0x00F6` | mouse buttons 1 and 3 |
| `0x00F9`/`0x00FA`, `0x00FB`/`0x00FC` | mouse wheel up/down, left/right |
| `0x51nn` | momentary layer `nn` (`0x5101` Fn) |

Blocks 3 and 4 are identical; block 2 differs from block 1 in 91 bytes, block 3 in 200 `(JIS)`.

## Edge cases

- Reading never changes the part. A read with `n` = 32 starting at `0x7FF0` should return `0x7FF0`–`0x7FFF` then
  `0x0000`–`0x000F` (roll-over inside one read is usual for such parts but **unverified**; only addresses at and
  above `0x8000` were seen to wrap, each in its own read).
- `AT+EEREAD` with `addr` = `5c` reads the identification page; allowed (read only).
- If the bus is held by a pad, every EEPROM read fails the idle check; the EEPROM cannot be reached until the pad
  lets go ([i2c.md](i2c.md)).

## Test vectors

From our unit's dump `(JIS)`; they hold for that unit as long as its settings are unchanged. Each with a lease.

| Command | `data=` |
|---|---|
| `AT+EEREAD=PB9,PB8,54,0,10` | `e9fe0000000000ff0000000000000000` |
| `AT+EEREAD=PB9,PB8,54,36,20` | `0029001e001f00200021002200230024002500260027002d002e004c002a002b` |
| `AT+EEREAD=PB9,PB8,54,126,4` | `00a5003a` |
| `AT+EEREAD=PB9,PB8,54,f20,8` | `0000002512050000` |
| `AT+EEREAD=PB9,PB8,54,7fe0,20` | 32 bytes of `ff` |
| `AT+EEREAD=PB9,PB8,54,8000,10` | same as offset `0` (wrap) |

`AT+EEREAD=PB9,PB8,54,10000,1` and `AT+EEREAD=PB9,PB8,54,0,21` → usage errors.

Layer 0 of block 1, rows 0–7 × columns 0–14 (hex keycodes):

```
r0  0029 001e 001f 0020 0021 0022 0023 0024 0025 0026 0027 002d 002e 004c 002a
r1  002b 0014 001a 0008 0015 0017 001c 0018 000c 0012 0013 002f 0030 0000 0089
r2  00e0 0004 0016 0007 0009 000a 000b 000d 000e 000f 0033 0034 0032 0000 0028
r3  00e1 001d 001b 0006 0019 0005 0011 0010 0036 0037 0038 0087 0052 00e5 0000
r4  5101 0035 00e3 00e2 0091 002c 0090 0088 0000 00e6 5103 0050 0051 004f 0000
r5  0000 0000 0000 0000 00f4 5102 00f6 0000 0000 0000 0000 0052 0051 0000 0000
r6  0000 0000 0000 0000 0000 0000 0000 0000 0000 0000 0000 0050 004f 0000 0000
r7  0000 0000 0000 00fb 00fc 0000 0000 0000 0000 0000 0000 00f9 00fa 0000 0000
```

Physical keys occupy rows 0–4 and the three buttons under the space bar (row 5, columns 4–6); the entries at
(5, 11), (5, 12), (6, 11), (6, 12) and in row 7 repeat on every layer and are the gesture pads' default actions
`(likely)`.
