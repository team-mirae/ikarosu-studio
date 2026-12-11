# Host side: installing an image through PFU's updater

## Purpose

What our host flasher (macOS first, Linux too) does to install an application image: find the keyboard, get it
into PFU's updater, send the image with the updater's `F7`/`F6` protocol, and leave. It also reads PFU's firmware
container to install stock `MAIN`. The image format is in [image.md](image.md).

Hardware rule: the flasher MUST NOT send anything to a keyboard unless the user asked for that install. Its default
is a dry run that prints the plan; writing needs an explicit `--execute`-style flag.

## Device identities

| Mode | VID:PID | Interface | Reports |
|---|---|---|---|
| Stock application | `04fe:0015` on our unit `(JIS)`; `04fe:0016` on the US A2 `(US)` | vendor HID, usage page `0xFF60` (usage `0x61`) | 32-byte input and output, no report ID |
| PFU updater | `04fe:0015` `(JIS, US)` | vendor HID, usage page `0xFF00` (usage `0x01`); the only interface | 64-byte input and output, no report ID |
| Our diagnostic image | `1209:494B` ([console.md](console.md)) | CDC-ACM serial | — |
| Our keyboard firmware (later) | `1209:494C` | vendor HID, usage page `0xFF60` (Vial, [vial.md](vial.md)) | 32-byte input and output, no report ID |
| ST ROM DFU | `0483:df11` | — | never touched by the flasher |

- **Match by VID `0x04FE` and usage page, never by PID**: the application and the updater share `04fe:0015` on our
  unit. The stock application exposes several HID interfaces; only the `0xFF60` one takes vendor commands.
- If more than one keyboard matches, refuse and say so.

## Entering the updater

| Starting state | Action | Then |
|---|---|---|
| updater already up (`0xFF00` present) | none | flash |
| stock application (`0xFF60` present) | send output report `0B 02` followed by 30 zero bytes (32 bytes) on the `0xFF60` interface; no reply comes | wait up to 15 s for `0xFF00` |
| our image (CDC console) | send `AT+BOOT`, expect `OK` | wait up to 15 s for `0xFF00` |
| our keyboard firmware (`1209:494C`) | ask the user to hold A S D F (Vial unlock), then `0B 02` as for stock | wait up to 15 s for `0xFF00` |
| none of these | stop: "keyboard not found" | — |

- Stock may spend a few seconds talking to the gesture pads before it resets `(stock)`, so the wait is 15 s.
- `0B 01` sends the stock application into ST's ROM DFU, which under RDP 1 is a dead end. The flasher MUST NEVER
  send it.
- The updater stays until it is flashed or power-cycled. A power cycle without flashing starts the installed
  application again `(US)`.

## Updater protocol

Each message is one 64-byte report (no report ID), zero-padded. On Linux `hidraw` the written buffer is `00`
followed by the 64 bytes; on macOS the report is sent as report ID 0 with the 64 bytes. Replies are 64-byte input
reports; a leading `00` surfaced by the OS is dropped.

Header: request `F7 <cmd> <~cmd> <type>`, reply `F6 <cmd'> <~cmd'> <type>`, where `~` is the bitwise NOT and
`type` is `00` (the STM32 application) for everything we send. Multi-byte numbers are big-endian.

| Step | Request | Expected reply prefix |
|---|---|---|
| Start | `F7 31 CE 00 08 00 84 00 <size, 3 bytes>` | `F6 41 BE 00 08 00 84 00 <size>` |
| Send (per packet) | `F7 33 CC 00 <offset, 3 bytes> <sum8 of data> <data, up to 56 bytes>` | `F6 42 BD 00 <offset + data length, 3 bytes> <same sum8>` |
| End | `F7 34 CB 00 <sum8 of the whole image>` | `F6 44 BB 00 <same sum8>` |
| Exit | `F7 63 9C 00` | none (do not wait for one) |

- Packets carry the image in order: packet `i` holds bytes `56·i` to `56·i + 55`; the last one may be shorter. A
  full packet fills the report exactly (4 + 3 + 1 + 56 = 64).
- After each request, wait up to 3 s for one reply and require it to **start with** the expected prefix (later
  bytes are ignored). Anything else, or no reply: abort at once. No retries, no skipping.
- The updater checks each packet's sum, the received count, and the whole-image sum at End `(US)`.
- After Exit the updater starts the new image; on our unit the reference image enumerated without a replug `(JIS)`.
  The flasher waits up to 15 s for the new identity and reports what appeared; if nothing does, it tells the user
  to unplug for 5 s and replug (with batteries out).
- A US stock install of 92,750 bytes (1,657 packets) took about 7 s `(US)`.

Optional, before Start: the version query `F7 01 FE 00 02` → reply starting `F6 02 FD 00 02` `(US: vendor tool;
unverified on JIS)`. The flasher MAY send it to confirm the updater answers; it MUST NOT fail if the rest of the
reply is unexpected.

### Never sent

Any `type` other than `00` (Bluetooth `01`, pads `02`–`05`); the Bluetooth/pad relay command (`F7 61 9E ...`); a
Start address other than `08 00 84 00`; any command byte not in the table above. Updating the nRF52 or the pads is
out of scope and can break them.

## Before sending: checks

1. The image passes the [image.md](image.md) checks (vector words, length limit, trailer CRC), or it is the `MAIN`
   section of a container that passes the container checks below.
2. Print the plan: file, size, packet count, last packet size, whole-image sum8, and the Start, first Send, last
   Send and End requests in hex.
3. Without the execute flag, stop here.

## PFU container (`PD-ID120_B209_JP.bin`)

Six records, then a 32-byte tail `(JIS)`:

- **Record:** 16-byte header, then the payload padded with `0xFF` to a multiple of 16. Header: 4-byte ASCII tag
  (`MAIN`, `BT␠␠`, `TP1␠`, `TP2␠`, `TP3␠`, `TP4␠`), 2 zero bytes, 32-bit sum of the payload, 2-byte version,
  32-bit payload length. Records follow each other directly, in that order.
- **Tail:** model string, NUL-padded to 16 bytes, then firmware version string, NUL-padded to 16 bytes.
- The flasher checks every header's sum against its payload and requires the model `PD-ID120B` (a different model
  needs an explicit override flag), then installs only the `MAIN` payload, unmodified.
- Vendor containers are never committed.

## Edge cases

- The application is already in the updater after a cut-off install: Start works from there `(likely: the vendor
  tool has a recovery path for exactly this)`.
- A reply to Send that echoes the right command but a different count means the updater lost a packet: abort; the
  user re-runs the install from the start.
- The keyboard re-enumerates between Entering and Start: the flasher reopens the device by usage page, not by a
  saved OS path.
- Logs MUST NOT contain the USB serial number string or a chip UID in anything meant to be shared.

## Test vectors

1. Mode-change report: `0b 02` + 30 × `00` (32 bytes).
2. **Synthetic 38-byte image** from [image.md](image.md) (dry run only):
   - Start: `f7 31 ce 00 08 00 84 00 00 00 26` → expect `f6 41 be 00 08 00 84 00 00 00 26`
   - Send 0: `f7 33 cc 00 00 00 00 96` + the 38 bytes + 18 × `00` → expect `f6 42 bd 00 00 00 26 96`
   - End: `f7 34 cb 00 96` → expect `f6 44 bb 00 96`
   - Exit: `f7 63 9c 00` + 60 × `00`
3. **Reference prober, 85,918 bytes** `(JIS, installed 2026-12-11)`: Start `f7 31 ce 00 08 00 84 00 01 4f 9e`;
   1,535 packets, the last of 14 bytes at offset `0x014f90` (`f7 33 cc 00 01 4f 90 ..`, expect count `01 4f 9e`);
   End `f7 34 cb 00 48`.
4. **Stock JIS B2.09 `MAIN`, 93,010 bytes** `(JIS)`: Start `f7 31 ce 00 08 00 84 00 01 6b 52`; 1,661 packets, last
   50 bytes; End `f7 34 cb 00 e7`.
5. **Container headers** `(JIS)`: `MAIN`: `4d41494e 0000 0090b5e7 0224 00016b52` (sum `0x0090B5E7`, version `0224`,
   length 93,010); `BT`: `42542020 0000 0074a539 0201 000123b8` (length 74,680). Container 271,024 bytes; records end
   at 270,992; tail model `PD-ID120B`, version `B209`.
6. Generic: a Send for 3 data bytes `01 02 03` at offset `0x000038` is `f7 33 cc 00 00 00 38 06 01 02 03` and
   expects `f6 42 bd 00 00 00 3b 06`.
