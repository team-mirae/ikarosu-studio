# Application image

## Purpose

The byte layout of an application image that PFU's updater accepts and boots, what the updater writes around it,
and the checks our image packer must make. Consumers: the firmware's link layout ([platform.md](platform.md)), the
host-side packer and flasher ([firmup.md](firmup.md)).

## Flash map (STM32L433RC, 256 KiB, 2 KiB pages)

| Range | Contents | Ours? |
|---|---|---|
| `0x08000000`–`0x08005FFF` | PFU's updater code (last non-blank byte at `0x08005E93` on our unit) `(JIS)` | never |
| `0x08006000`–`0x08007FFF` | blank (`0xFF`) `(JIS)` | never |
| `0x08008000`–`0x0800800F` | app record, rewritten by the updater on every install (below) `(JIS)` | never written by us directly |
| `0x08008010`–`0x080083FF` | blank `(JIS)` | never |
| `0x08008400`–`0x0802EFFF` | application image | yes, only through the updater |
| `0x0802F000`–`0x0803FFFF` | blank on our unit; stock code holds pointers to `0x0802F000` and `0x0802F108` `(stock)`, purpose unknown on JIS `(open)` | no, until a later spec claims it |

- Our firmware MUST NOT erase or program flash itself in milestone 1. The only writer is PFU's updater.
- The page holding `0x08008000` also holds the first 1 KiB of the image, so every install erases and rewrites the
  app record together with the image start `(likely)`.

## Image layout

An image is one contiguous byte string, installed at `0x08008400`:

1. **Payload.** Starts with the Cortex-M4 vector table at offset 0; there is no header in front of it `(stock, JIS)`.
   - Word 0 (initial SP): 4-byte aligned, `0x20000000 < SP <= 0x2000FFF0` (the top 16 bytes of RAM are reserved,
     [platform.md](platform.md)).
   - Word 1 (reset handler): odd (Thumb bit), and the address minus 1 lies inside the payload.
   - The table is at least as long as the core's 16 entries plus every STM32L433 interrupt the image enables; unused
     entries point to a handler that enters the updater ([failsafe.md](failsafe.md)).
   - Gaps between loadable sections are filled with `0xFF`. The payload is padded with `0xFF` to a multiple of 4
     bytes. Both stock and the reference images have payload length ≡ 0 (mod 4) `(JIS)`; whether the updater
     requires it is `(open)`, so the packer MUST pad.
2. **Trailer**, 22 bytes, appended right after the padded payload:

| Offset in trailer | Bytes | Meaning |
|---|---|---|
| 0–11 | `ff ff 11 df 83 04 00 01 55 46 44 10` | Standard USB DFU file suffix head: bcdDevice `0xFFFF`, idProduct `0xDF11`, idVendor `0x0483`, bcdDFU `0x0100`, signature `UFD`, length 16 |
| 12–15 | CRC, little-endian | CRC-32 (IEEE 802.3, reflected, polynomial `0xEDB88320`, initial `0xFFFFFFFF`) over payload + trailer bytes 0–11, **without** the final XOR (the DFU suffix convention). Equivalently: zlib `crc32(...)` XOR `0xFFFFFFFF` |
| 16–17 | `02 24` | Build number field. Stock US B0.09 and JIS B2.09 both carry `02 24`; the updater copies these bytes into the app record. Our images MUST carry `02 24` `(decided)`: what the updater does with other values is `(open)` |
| 18–21 | `00 00 00 00` | Stock has a 4-byte value whose algorithm is unknown; zeros boot `(US: stock with zeros; JIS: reference prober with zeros)` |

- Total image length = padded payload + 22; it MUST NOT exceed `0x0802F000 - 0x08008400` = 158,720 bytes (decimal).
- An image MUST NOT rely on its own trailer or on flash past its end at run time.

## Checksums the install path uses

- **8-bit sum:** sum of every image byte (payload and trailer) modulo 256. Sent in `FirmupEnd` and checked by the
  updater ([firmup.md](firmup.md)). This is the only whole-image check the updater makes `(US, JIS)`.
- **Per-packet 8-bit sum:** the same sum over each packet's data bytes.
- **32-bit sum:** sum of every image byte modulo 2³². Stored by the updater in the app record; also in the PFU
  container's section header ([firmup.md](firmup.md)).

There is no signature. The DFU CRC is not known to be checked by the updater `(open)`; our packer writes a correct
one anyway and our flasher verifies it before sending (a cheap guard against a truncated file).

## App record at `0x08008000` (written by the updater)

Four little-endian words, written on every install `(JIS, US)`:

| Word | Value |
|---|---|
| 0 | 32-bit sum of the installed image |
| 1 | image length in bytes |
| 2 | bytes `02 24 00 00` (the trailer's build-number field, then zeros; which bytes the updater copies is `(open)`) |
| 3 | `0` |

Whether the updater validates this record at boot is `(open)`. Our firmware MAY read it (for `AT+INFO`) but MUST
NOT depend on it.

## Flash state after an install

Observed after installing an 85,918-byte image over a larger one `(JIS)`:

- Image bytes from `0x08008400` to `0x0801D39D`.
- `0x00` from the image end to the next 1 KiB boundary (`0x0801D39E`–`0x0801D3FF`).
- `0xFF` to the end of that 2 KiB page (`0x0801D400`–`0x0801D7FF`).
- Everything after that page **untouched**: stale bytes of the previously installed stock image remained from
  `0x0801D800`. (Stock B2.09 itself ends at `0x0801EF51`; `0x0801EF52`–`0x080243FF` read `0x00` and their origin is
  `(open)`.)

So the updater erases only the pages it writes. A host that verifies an install by dumping flash MUST compare only
`0x08008400` up to the image length, and MUST NOT treat bytes beyond it as part of the image.

## Packer behaviour (host tool)

Input: a linked ELF (or raw payload) whose load address is `0x08008400`. Output: the image file.

1. Collect loadable segments, sort by address; the first MUST start at `0x08008400`; overlaps are an error.
2. Fill gaps with `0xFF`; pad to a multiple of 4 with `0xFF`.
3. Check word 0 and word 1 as above; refuse otherwise.
4. Append the trailer; refuse if the total exceeds 158,720 bytes.
5. Report: length, 8-bit sum, 32-bit sum, packet count (`ceil(len / 56)`), size of the last packet.

A `check` mode verifies an existing image: vector words, length limit, trailer head, CRC (ignoring trailer bytes
18–21, which stock fills with an unknown value).

## Edge cases

- An image whose reset vector points outside the payload, or whose SP is in the reserved top 16 bytes, MUST be
  refused by the packer and by the flasher: it would hang before the watchdog starts.
- A payload length that is already a multiple of 4 gets no padding.
- Because the payload is padded to a multiple of 4 and the trailer is 22 bytes, every image length is ≡ 2 (mod 4)
  and the largest possible image is 158,718 bytes (payload 158,696).
- The stock `MAIN` section of a PFU container passes every packer check (it is installed unmodified, trailer
  included).

## Test vectors

1. **Synthetic minimal image** (never install: its reset handler is an endless loop). Payload, 16 bytes:
   `f0 ff 00 20 09 84 00 08 fe e7 fe e7 fe e7 fe e7`. Image, 38 bytes:
   `f0ff0020 09840008 fee7fee7 fee7fee7 ffff11df 83040001 55464410 8c4ef108 0224 00000000`
   (CRC field `8c 4e f1 08`). 8-bit sum `0x96`, 32-bit sum `0x00001096`, 1 packet of 38 bytes.
2. **Reference prober as installed on our unit** `(JIS)`: 85,918 bytes; initial SP `0x2000FFF0`, reset `0x08008591`;
   trailer `ff ff 11 df 83 04 00 01 55 46 44 10 02 8c 87 98 02 24 00 00 00 00`; 8-bit sum `0x48`; 32-bit sum
   `0x008B2E48`; 1,535 packets, last 14 bytes. App record read back:
   `48 2e 8b 00 9e 4f 01 00 02 24 00 00 00 00 00 00`.
3. **Stock JIS B2.09 `MAIN`** (from `PD-ID120_B209_JP.bin`): 93,010 bytes; SP `0x20000800`, reset `0x080086C1`;
   trailer CRC field `48 f2 51 ff` (verifies), build `02 24`, last four bytes non-zero (unknown algorithm);
   8-bit sum `0xE7`; 32-bit sum `0x0090B5E7`; 1,661 packets, last 50 bytes.
4. **Limits:** a payload of 158,696 bytes (decimal) packs to 158,718 and is accepted; 158,697 pads to 158,700, packs
   to 158,722 and is refused. SP `0x2000FFF4` is refused; SP `0x2000FFF0` is accepted. Reset vector `0x08008400`
   (even) is refused.
