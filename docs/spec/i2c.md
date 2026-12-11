# I²C bus on PB9/PB8

## Purpose

Master access to the internal I²C bus: the four gesture pads and the settings EEPROM. Milestone 1 uses it read-only
from the console (scan, reads, EEPROM reads). Later images share it between the pad driver, EEPROM access and the
console through the lease described here.

## The bus

| Item | Value |
|---|---|
| SDA | `PB9` `(JIS)` |
| SCL | `PB8` `(JIS)` |
| Pull-ups | external, both lines `(JIS: an open-drain scan found devices)` |
| Devices | `0x08` Side Left pad, `0x09` Front Left pad, `0x0A` Front Right pad, `0x0B` Side Right pad, `0x54` EEPROM, `0x5C` EEPROM identification page `(JIS: scan)`; pad names per address `(US)` |
| Pad interrupt lines | `PB2`, `PB3`, `PB1`, `PB0` for `0x08`–`0x0B` ([pins.md](pins.md)); not used in milestone 1 |

7-bit addresses throughout (`0x54` is `0xA8`/`0xA9` on the wire).

## Electrical rules

- **Open-drain only.** A line is either released (input, no internal pull; the external pull-up raises it) or
  driven low. Neither line is ever driven high.
- **Between commands** both pins are in their reset state (analog, no pull). A command takes them, and gives them
  back on every exit path, including errors and timeouts.
- **Speed:** standard mode or slower. Each SCL low and high phase lasts at least 5 µs; about 50 kHz is the target
  (the reference ran at about 50 kHz `(US)`). The implementation may bit-bang or use the `I2C1` peripheral
  (alternate function 4, open-drain, no pull) as long as every rule here holds.

## Idle check

Before a command drives anything: enable the internal pull-down on both lines, wait 2 ms, and require both to read
high (external pull-ups beat the internal ~40 kΩ pull-downs; an unconnected pin or a held line does not). Then
switch both to released. Failure → `ERROR: both lines must idle high`, pins back to reset state, nothing driven.

## Clock stretching

Every time the master releases SCL it waits for SCL to read high before going on, for up to **1 s**:

- A sleeping pad holds SCL low from its own address byte until its next wake: up to about 112, 179 or 470 ms
  nominal depending on its sleep state, and its oscillator is only good to about ±60 % `(US, read from pad
  firmware)`. 1 s covers that.
- If SCL is still low after 1 s, the transfer is dead: release both lines, stop clocking, and fail the command with
  `ERROR: bus timeout`. The master MUST NOT clock further bits against a held clock (it would read shifted data as
  good) and MUST NOT give up on a stretch earlier than 1 s.
- **Never abandon a transfer while SCL is held.** A driver that dropped transfers after 5 ms left a pad holding SCL
  low until power was removed `(US, 2026-12-01)`. Nothing on the STM32 side can reset a pad or cut its power; the
  only cure is removing all power (USB out, no batteries) for about 5 s.

## Transfers

- START, STOP, repeated START, 9-clock bytes with ACK as usual. The master samples SDA while SCL is high.
- **Read phase:** ACK every byte except the last, NACK the last, then STOP.
- **NACK** of an address or a written byte: STOP at once, then fail.
- Every transfer ends in STOP, on success and on NACK.
- **Recovery** after a transfer that was cut short (time budget exceeded): release SDA; wait for SCL (1 s rule); while
  SDA reads low, give up to 9 clock pulses (each with the stretch wait); if SDA is then high, send STOP. If either
  line stays low, leave both released; the next idle check reports it.

## What the master may send (milestone 1)

No data is ever written to any device. The only bytes that follow an address with the write bit are:

- one register-select byte (`AT+WRRD`), or two memory-address bytes (`AT+EEREAD`, [eeprom.md](eeprom.md)),
  **always followed by a repeated START**, never by STOP;
- nothing at all (`AT+SCAN`: address, then STOP).

These never start an EEPROM write cycle and never change pad registers (a pad acts only on data bytes `(US, read)`).
A transaction ended by STOP does release that pad's interrupt line and resets its swipe reference `(US, read)`;
harmless in milestone 1.

## Time budget per command (`T_op`)

Each command has a worst case that includes one full stretch (1,200 ms with margin). If a command overruns it, the
master runs recovery and fails with `ERROR: bus timeout`.

| Command | `T_op` (ms, decimal) |
|---|---|
| `AT+SCAN` | 5,050 (250 plus one stretch for each of the four pads) |
| `AT+READ`, `n` bytes | 1,205 + 2n |
| `AT+WRRD`, `n` bytes | 1,209 + 2n |
| `AT+EEREAD`, `n` bytes | 1,211 + 2n |

Recovery may add up to one more stretch (1 s) after `T_op`.

## Lease

A lease is a deadline, not a lock, so it frees itself if the host goes away.

- `AT+I2CLEASE=<ms>`, `ms` decimal: the lease now ends `ms` from now (replacing any earlier deadline, longer or
  shorter). `0` ends it at once. Reply `+LEASE: granted_ms=<remaining ms, decimal>`, then `OK`.
- A bus command first checks the lease, before touching a pin: none → `ERROR: no I2C lease`; less than `T_op`
  remaining → `+LEASE: need_ms=<T_op> have_ms=<remaining>`, then `ERROR: lease too short`. Otherwise it runs, even
  if the lease ends while it runs.
- Milestone 1 has no other bus user, so a lease is granted at once. Later images: the pad driver and EEPROM code
  give the bus up before `AT+I2CLEASE` replies, stay off it while a lease runs or a console command still holds
  the pins, and take it back afterwards (detailed in the pad-driver spec).

## Commands

Argument rules and the `PB9,PB8` restriction are in [console.md](console.md). `addr` hex `< 0x80`, `n` hex 1–32
(`20` = 32 bytes), `reg` hex `0x00`–`0xFF`; out of range → usage error, nothing driven.

- **`AT+SCAN=PB9,PB8`**: for each address `0x08`–`0x77` in order: START, address + write, read the ACK bit, STOP.
  One `+I2C: addr=0x<2 hex>` per acknowledging address, then `+SCAN: count=<decimal>`, `OK`. Reserved addresses
  `0x00`–`0x07` and `0x78`–`0x7F` are not probed.
- **`AT+READ=PB9,PB8,<addr>,<n>`**: START, address + read; NACK → `ERROR: no ack`. Read `n` bytes, STOP;
  `+DATA: addr=0x<2 hex> data=<2n hex>`, `OK`.
- **`AT+WRRD=PB9,PB8,<addr>,<reg>,<n>`**: START, address + write, `reg`, repeated START, address + read, read `n`,
  STOP; `+DATA: addr=0x<2 hex> reg=0x<2 hex> data=<2n hex>`, `OK`. NACK at any byte → STOP, `ERROR: no ack`.
- **`AT+EEREAD`**: see [eeprom.md](eeprom.md).

## Edge cases

- All four pads asleep during `AT+SCAN`: up to four stretches, within `T_op`.
- A pad holding SCL permanently: idle check fails on every command; report it, do nothing else.
- `AT+READ` of a pad reads from its last written offset, not where the last read ended `(US, read)`.
- A pad NACKs a register select of `0x20` or more `(US, read)` → `ERROR: no ack`.
- A pad returns `0xFF` for bytes past its 32-byte buffer `(US, read)`.

## Test vectors

1. `(JIS)` With a lease: `AT+SCAN=PB9,PB8` →
   `+I2C: addr=0x08`, `+I2C: addr=0x09`, `+I2C: addr=0x0a`, `+I2C: addr=0x0b`, `+I2C: addr=0x54`,
   `+I2C: addr=0x5c`, `+SCAN: count=6`, `OK`.
2. No lease: `AT+SCAN=PB9,PB8` → `ERROR: no I2C lease`, pins untouched.
3. `AT+I2CLEASE=1000` → `+LEASE: granted_ms=1000` (or 999), `OK`; then at once `AT+SCAN=PB9,PB8` →
   `+LEASE: need_ms=5050 have_ms=<at most 1000>`, `ERROR: lease too short`.
4. `AT+I2CLEASE=0` → `+LEASE: granted_ms=0`, `OK`.
5. `AT+SCAN=PB7,PB8` → `ERROR: only PB9,PB8`.
6. **Unverified on JIS** (pad identity byte, `0x42` on the US unit's Side Right pad; our container's `TP4` section
   carries version `42 00`): `AT+WRRD=PB9,PB8,0b,06,1` → `+DATA: addr=0x0b reg=0x06 data=42`.
7. **Unverified:** `AT+WRRD=PB9,PB8,0b,20,1` → `ERROR: no ack`.
