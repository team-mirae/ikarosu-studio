# Diagnostic serial console

## Purpose

A text console over USB, the only window into a running image under RDP 1. Milestone 1 uses it for chip info,
flash dumps, the I²C bus and the way back to the updater. The design is ours; command names and reply formats of
the commands we share with the reference prober are kept, so the existing host scripts and captured transcripts
work against our image unchanged (REENGINEER.md, Phase 3).

## USB identity (milestone 1)

- Full-speed device, one CDC-ACM function (communication interface with its notification endpoint, data
  interface with bulk IN and OUT, 64-byte packets). No HID interface in milestone 1.
- VID:PID `1209:494B` `(decided 2026-12-11)`: our diagnostic image. Our keyboard firmware will be `1209:494C`. Both
  are requested from pid.codes (VID `0x1209`, open-source PIDs) and free in its registry as of 2026-12-11; until the
  allocation is accepted, binaries stay on our own bench. Never `04fe:*`: nothing may mistake our images for PFU's
  application or updater.
- Strings: manufacturer `ikarosu-studio`, product `HHKB Studio diagnostic`, serial number = the chip UID as 24
  lowercase hex digits (lets hosts tell units apart; the UID never goes into the repository).
- Bus-powered, 100 mA. No remote wake-up.
- In the keyboard firmware (`1209:494C`) the same console is a second USB function, present only when DIP SW2 was
  ON at start-up ([matrix.md](matrix.md#dip-switches)); the commands that drive pins or the pad bus are then
  limited to what the keyboard firmware allows (later spec). Allowed so far: the read-only EEPROM pair
  `AT+I2CLEASE` and `AT+EEREAD` (for dumps), `AT+MATRIX`, `AT+GPIO` (read-only), `AT+CONTROLS`, and the two below.
- **`AT+EEWRITE=<off>,<hex bytes>`** (keyboard firmware): writes 1–16 bytes (2–32 hex digits) at `off` in the EEPROM
  at `0x54`, only inside `0x3C00`–`0x5A8F` and one 16-byte block ([eeprom.md](eeprom.md#writing-keyboard-firmware-only)).
  Needs an I²C lease of at least 2600 ms and the presence chord (kind "EEPROM write"; DIP SW1 ON grants at once).
  Replies `+EEWRITE: off=0x<4 hex> n=<dec>` and `OK`, or `ERROR: ` with one of `outside the writable area`,
  `presence required`, `writes stopped`, `bus busy`, `bus error`, `write protected`, `write cycle timeout`,
  `verify failed`.
- **`AT+STORE`** (keyboard firmware): `+STORE: writes=<0|1> stopped=<0|1>[ (<reason>)] saves=<dec> failed=<dec>
  last=<status> load_error=<0|1> stored=<p1>,<p2>,<p3>,<p4> pending=<4 bits>`, where each profile is `-` (built-in)
  or its slot and generation (`A1`, `B2`, …) and pending shows profiles changed but not yet saved (profile 1 first).
- The console works whether or not the host asserts DTR. The image does not reset or change behaviour on line-coding
  or control-line changes.

## Line discipline

- **Input:** bytes `0x20`–`0x7E` are collected into a line; CR or LF ends it; an empty line is ignored (so CR LF is
  one terminator); every other byte is dropped. A line longer than 96 characters is answered with
  `ERROR: line too long` once its terminator arrives, and not executed.
- **Output:** lines of printable ASCII ending in CR LF. Hex in replies is lowercase.
- **One command at a time.** A command runs to completion before the next line is read. Input that arrives meanwhile
  is buffered (at least 128 bytes; beyond that bytes are dropped) and processed afterwards.
- **Host not reading:** each output line waits at most 250 ms for the host to take it, then is dropped; a line cut
  short is followed by CR LF before the next line, so lines never glue together. `AT+DUMP` waits up to 2 s per line
  and aborts instead ([below](#atdump)). No command may hang on its output.
- USB packet boundaries carry no meaning. If the image sends full 64-byte packets it MUST also send the
  zero-length packet that ends a transfer, or it MUST avoid full-size packets.
- Disconnect, bus reset or suspend in the middle of a command: the command finishes (or times out on output), its
  remaining output is dropped, and the console is ready again after the host reconnects.

## Command syntax

- `AT` alone → `OK` (presence check).
- `AT+<VERB>` or `AT+<VERB>=<arg>[,<arg>...]`. `AT` and the verb are case-insensitive; spaces around arguments are
  ignored; at most 8 arguments; an empty argument is an error.
- Numbers are hex with an optional `0x`/`0X`, except where marked decimal. Pin names are `P<port><n>`,
  case-insensitive (`PB9`).
- Every command ends with exactly one final line: `OK` or `ERROR: <reason>`. Data lines before it start with
  `+<TAG>: ` followed by `key=value` pairs separated by single spaces. Hosts MUST ignore keys they do not know.
- A line that does not start with `AT` → `ERROR: not an AT command`. An unknown verb → `ERROR: unknown command`.
  Bad arguments → `ERROR: usage: <syntax>`. Other reason texts are free; hosts match only the `ERROR:` prefix.

## Commands (milestone 1)

| Command | Does | Spec |
|---|---|---|
| `AT` | presence | here |
| `AT+HELP` | one `+HELP: <text>` line per command, then `OK` | here |
| `AT+INFO` | chip, reset and protection state | here |
| `AT+DUMP=<addr>,<len>` | hex dump of flash, system memory or RAM, with CRC-32 | here |
| `AT+I2CLEASE=<ms>` | take the pad bus for `ms` (decimal); `0` releases | [i2c.md](i2c.md) |
| `AT+SCAN=<sda>,<scl>` | address probe `0x08`–`0x77` | [i2c.md](i2c.md) |
| `AT+READ=<sda>,<scl>,<addr>,<n>` | read `n` bytes (1–32) from a device's current pointer | [i2c.md](i2c.md) |
| `AT+WRRD=<sda>,<scl>,<addr>,<reg>,<n>` | 1-byte register select, repeated START, read `n` (1–32) | [i2c.md](i2c.md) |
| `AT+EEREAD=<sda>,<scl>,<addr>,<off>,<n>` | 2-byte memory address, repeated START, read `n` (1–32) | [eeprom.md](eeprom.md) |
| `AT+BOOT` | `OK`, about 100 ms pause, enter PFU's updater | [platform.md](platform.md) |
| `AT+RESET`, `AT+RST` | `OK`, about 100 ms pause, restart | [platform.md](platform.md) |
| `AT+FAILTEST=<case>` | `OK`, then trigger a failsafe path (`HANG`, `FAULT`, `LOCKUP`, `USB`) | [failsafe.md](failsafe.md) |

The bus commands take pin arguments for compatibility with the reference, which searched for the bus. Our image
knows it: `<sda>,<scl>` MUST be `PB9,PB8`; anything else → `ERROR: only PB9,PB8`.

Deliberately not in milestone 1 (reference prober had them): pin survey, matrix watch, pin pairs, pin edge watch,
I²C streaming watches, LED tests, Bluetooth UART exchanges, pad bootloader commands. They come with the specs of
their subsystems.

### `AT+INFO`

Data lines, in this order, each `+INFO: <key>=<value>`:

| Key | Value |
|---|---|
| `version` | our image's version string |
| `uid` | 96-bit unique ID, 24 lowercase hex digits, the 12 bytes in address order from `0x1FFF7590` |
| `flash_kib` | flash size register (`0x1FFF75E0`, low 16 bits), decimal |
| `vtor` | `VTOR`, 8 hex digits |
| `rcc_csr` | `RCC_CSR` as captured at start-up, 8 hex digits |
| `own_watchdog` | `true` if this start followed our own watchdog reset, else `false` (always `false` in practice: such a start enters the updater) |
| `optr` | `FLASH_OPTR`, 8 hex digits |
| `rdp` | `0` if RDP byte is `0xAA`, `2` if `0xCC`, else `1` |
| `pcrop1sr`, `pcrop1er`, `wrp1ar`, `wrp1br` | those flash option registers, 8 hex digits each |
| `handoff_a`, `handoff_b` | hand-over words A and B as found at start-up, 8 hex digits ([platform.md](platform.md)) |
| `app_record` | the 16 bytes at `0x08008000`, 32 hex digits ([image.md](image.md)) |

The first twelve keys match the reference prober; the last three are ours.

### `AT+DUMP`

- Arguments: start address and length, hex. The whole range MUST lie inside one of `0x08000000`–`0x0803FFFF`
  (flash), `0x1FFF0000`–`0x1FFF780F` (system memory, OTP, device ID, option bytes), `0x20000000`–`0x2000FFFF`
  (RAM), and length ≥ 1; otherwise `ERROR: outside flash, system memory and RAM`, no data lines. Address overflow is
  outside.
- One line per 32 bytes: `+DUMP: <addr> <hex>`, `addr` 8 hex digits, `hex` the bytes with no spaces; the last line
  may be shorter.
- Then `+CRC: crc32=<8 hex> len=<len hex>`: CRC-32 as zlib computes it (reflected `0xEDB88320`, initial and final
  XOR `0xFFFFFFFF`) over every byte dumped.
- Reads are byte reads, volatile, in address order.
- If a line is not taken within 2 s: stop, `ERROR: host stopped reading; dump incomplete`, no `+CRC`.
- The watchdog stays fed throughout ([failsafe.md](failsafe.md)); a full 256 KiB dump is 8,192 lines.

## Timing

- `OK` for `AT` within 10 ms of the terminator.
- `AT+BOOT`/`AT+RESET`: the reset follows `OK` by 50–200 ms.
- A full flash dump is limited by the host; no number is specified.

## Edge cases

- `at+info` and `At+Info` work; `AT+` alone → `ERROR: unknown command`.
- `AT+DUMP=0803FFF0,20` crosses the end of flash → error. `AT+DUMP=0803FFF0,10` → one 16-byte line.
- `AT+DUMP=08000000,0` → error.
- Reading the console's own RAM with `AT+DUMP` is allowed and changes nothing.
- A command typed while `AT+DUMP` runs is executed after it.

## Test vectors

Inputs end in CR; outputs end in CR LF (not shown).

```
> AT
< OK
> at+dump=08000000,8
< +DUMP: 08000000 e0910020a1010008
< +CRC: crc32=944234e1 len=8
< OK
> AT+DUMP=08006000,20
< +DUMP: 08006000 ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff
< +CRC: crc32=ff6cab0b len=20
< OK
> AT+DUMP=0,10
< ERROR: outside flash, system memory and RAM
> AT+FOO
< ERROR: unknown command
> hello
< ERROR: not an AT command
```

Values from our unit `(JIS)`, independent of the installed image:

- `AT+DUMP=08000000,8000` (PFU's updater without the app record) ends `+CRC: crc32=e856d4b0 len=8000`.
- `AT+INFO` includes `+INFO: optr=fffff8bb` and `+INFO: rdp=1`.

Depending on the installed image (for comparison with the reference prober's run, hardware log 2026-12-11):
`AT+DUMP=08000000,40000` ended `crc32=cfb5707b` with the 85,918-byte reference prober installed.
