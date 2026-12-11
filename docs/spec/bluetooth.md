# Bluetooth link (nRF52 on `USART2`)

## Purpose

How the keyboard firmware drives the Bluetooth chip: the serial link to the Nordic nRF52, its framing, every command
and event stock uses, acknowledgement and retry rules, the start-up order, where pairing data lives, and how the
controls of [controls.md](controls.md) (BT 1–4, Pair 1–4, Pair current, Output USB, Battery) map onto the link. Battery
measurement, `PC5` and the power switch are in [power.md](power.md). Status LEDs: [below](#status-leds).

Sources: PFU's stock JIS firmware B2.09, both the STM32 application and the nRF52 application in the same container
(nRF version `0201`), read by disassembly `(stock)`; the reference project's notes and its 2026-12-01 bench
observations on the US unit `(US)`. Nothing here has been seen on our unit yet: every exchange is **unverified** on
JIS. Our firmware never writes to the nRF52's flash, never updates it and never uses its factory-test or DFU
commands.

## Terms

- **Slot** 1–4: one of the nRF52's four Bluetooth identities. Stock advertises slot `n` under the name
  `HHKB-Studio<n>` (`HHKB-Studio1` … `HHKB-Studio4`) `(stock)`. controls.md's "Bluetooth profile 1–4" is a slot.
  Slots have nothing to do with the four keymap profiles of [keymap.md](keymap.md).
- **Output**: where key reports go, USB or one slot. It changes only on an explicit command (README, deliberate
  difference 1).
- **Present**: the nRF52 has answered the address query since start-up (below).
- **Connected**: the last link-state event for the current slot was "connected" and no "disconnected" followed.

## Pins

| Pin | Role | Electrical | Confidence |
|---|---|---|---|
| `PA2` | `USART2` TX, STM32 → nRF52, alternate function 7 | push-pull (UART), idles high | `(stock; US observed)` |
| `PA3` | `USART2` RX, nRF52 → STM32, alternate function 7 | input; nRF52 drives it | `(stock; US observed)` |
| `PB6` | nRF52 wake line, active low | open-drain, no internal pull, never driven high, never read | pin use `(stock)`; role `(likely)` |

No other STM32 pin controls the nRF52: stock has no reset line, no power switch and no flow control for it
`(stock)`. Whether `PA13` gates any supply the nRF52 uses is `(open)` ([pins.md](pins.md)); keep `PA13` low as the
firmware already does.

### `PB6`

Stock puts the nRF52 into its deepest sleep (System OFF) before the STM32 shuts down. The nRF52 then wakes only on
one of its pins going **low** (it sets that pin to input with pull-up and "sense low" just before) `(stock: nRF52
side)`. `PB6` is the only STM32 output that goes low at every stock start-up, so it is that wake line `(likely)`:

- A low level on `PB6` wakes an nRF52 in System OFF; waking from System OFF is a reset of the nRF52, which then
  boots and announces itself (below).
- While the nRF52 runs, a short low pulse is harmless: stock gives one at every start, soft resets included
  `(stock)`.
- Factory test holds `PB6` low for long periods ([pins.md](pins.md#pb6-and-the-nrf52)); our firmware never does.

**Rule:** at start-up (step 3 below) the firmware MUST pull `PB6` low (open-drain, output bit low) for 10 ms
(at least 1 ms, at most 20 ms) and then release it (output bit high, still open-drain, or back to reset state). It
MUST NOT drive `PB6` low at any other time, and MUST NOT drive it high. Our images never put the nRF52 into System
OFF, so after the first power-up with a stock-shut-down nRF52 this pulse is a no-op `(decided 2026-12-11, user)`.

## Where pairing data lives

- **Bonds** (keys, peer identities) live in the nRF52's own flash, managed by its BLE stack's peer manager, with a
  slot table (8 entries, 2 per slot) beside them `(stock: nRF52 side)`. The STM32 never sees, stores or sends
  pairing keys. The EEPROM holds none `(stock; JIS dump: no key-sized non-zero data)`.
- **Stock's EEPROM bytes** about Bluetooth ([eeprom.md](eeprom.md#layout-stock-jis-b209-data-one-unit)): the
  selected output at `0x0013` (bits 0–2) and a slot-recency word at `0x7F58`. They are stock's; our firmware never
  writes them and does not need to read them.
- **Our own state** (selected output, last selected slot): see [Persistence](#persistence).

Consequence: flashing our firmware, or going back to stock, keeps every pairing. Unpairing is only ever done by an
explicit command to the nRF52.

## Physical link

- `USART2` at 115,200 baud, 8 data bits, no parity, 1 stop bit, no flow control `(stock; US observed)`.
- Reset `USART2` through RCC before use ([platform.md](platform.md)); set `PA2`/`PA3` to alternate function 7 only
  after the UART is configured, so `PA2` goes straight to idle-high.
- Receive MUST run continuously from start-up (interrupt or circular DMA into a ring of at least 256 bytes),
  drained by the main loop; the nRF52 sends unsolicited frames at any time `(stock; US: the reference prober lost
  bytes when it did not)`. A framing, noise or overrun error resets the parser (below) and is counted.
- Transmit is a byte queue of at least 256 bytes. A frame is queued whole or not at all; once its first byte is on
  the wire, the rest follows without a gap longer than 1 ms. Never abandon a frame halfway: the nRF52's parser has
  no timeout and would stay out of step `(stock: nRF52 side)`.

## Framing

```
STM32 → nRF52:  FD  len  type  payload[len−1]
nRF52 → STM32:  FA  len  type  payload[len−1]
```

`len` counts `type` and the payload (so a frame is `len + 2` bytes). No checksum, no escaping `(stock)`. The sync
byte differs by direction.

### Receiver rules (STM32 side) `(decided, from stock and the reference's lessons)`

1. Hunt for `FA`; drop any other byte while hunting.
2. Read `len`. If `len` is 0 or above 34, drop the `FA` and resume hunting at the byte after it.
3. Read `len` more bytes. A gap of more than 5 ms between two bytes of one frame abandons the frame and resumes
   hunting at the byte after its `FA` (a 35-byte frame takes about 3 ms).
4. A complete frame is judged by `type`: `0x04` with `len` ≥ 2 is an event ([below](#nrf52--stm32-type-04));
   `0x05` with `len` = 33 is a raw report; anything else is dropped and counted.

Stock's own receiver is looser (no length bound, no gap timeout) `(stock)`; ours must accept every frame stock
accepts.

## STM32 → nRF52 frame types

| `type` | Name | `len` | Payload | Notes |
|---|---|---|---|---|
| `01` | keyboard | `09` | `mods, 00, k1 … k6` | boot-style 6-key report; byte 1 always `00` |
| `02` | mouse | `06` | `buttons, dx, dy, wheel, pan` | `dx`, `dy`, `wheel`, `pan` signed 8-bit, −127…127 |
| `03` | consumer | `03` | usage, 16-bit little-endian | `00 00` = released |
| `04` | command | `3 + n` | `cmd, sub, data[n]` | [below](#commands-stm32--nrf52-type-04) |
| `05` | raw | `21` | 32 bytes | vendor report (stock: VIA, usage page `0xFF60`) |
| `06` | system | `03` | usage, 16-bit little-endian | `00 00` = released |

All `(stock: both sides)`. The nRF52's HID report map, as the Bluetooth host sees it `(stock: nRF52 side)`:

- keyboard: 8 modifier bits, 1 reserved byte, 5 LED output bits, six 8-bit key usages 0–255;
- mouse: 8 buttons, then X, Y, wheel (Generic Desktop) and AC Pan (Consumer `0x0238`), each 8-bit, −127…127,
  relative;
- system control: one 16-bit usage, 0x01–0xB7 (0x81 power down, 0x82 sleep, 0x83 wake);
- consumer: one 16-bit usage, 0x001–0x29C;
- vendor (usage page `0xFF60`, usage `0x61`): 32 bytes in and 32 out.

**No NKRO over Bluetooth:** the keyboard report holds six keys. **No Vial over Bluetooth:** our firmware MUST NOT
send type `05` and ignores inbound type `05` `(decided 2026-12-11, user)`.

HID frames are fire-and-forget: no reply, no wait `(stock)`.

## Commands, STM32 → nRF52 (type `04`)

`FD len 04 cmd sub data…`. The nRF52 acts on these `(stock: nRF52 side)`; "Use" says what our firmware does.

| `cmd sub` | Data | nRF52 action | Reply | Use |
|---|---|---|---|---|
| `03 00` | — | version query | `FA 06 04 03` + 4 ASCII hex digits | start-up |
| `04 00` | — | address query | `FA 08 04 04` + 6 address bytes, least significant first | start-up presence |
| `06 05` | — | paired-slot query | `FA 04 04 06 05 mask` | after start, pair, unpair |
| `06 06` | centivolts, 16-bit **big-endian** | battery level for the BLE Battery Service | — | [battery](#battery-level) |
| `01 00` | slot (1–4) | select slot `n` and reconnect to its bonded host (drops any other link) | link-state events | BT `n` |
| `01 02` | slot (1–4) | pair slot `n`: delete the slot's old bond (if any), then advertise `HHKB-Studio<n>` for a new host | link-state events, then a mask | Pair `n` |
| `01 04` | slot (1–4) | delete slot `n`'s bond | mask later | unpair (console only) |
| `01 05` | mode, `01` | mode `01`: delete all bonds one by one, then send the mask; mode `00`: the same through the stack's "delete all"; mode `02`: reset the nRF52 | mask (modes 0, 1) | clear all (console only, mode `01`) |
| `01 06` | — | disconnect and stop advertising | — | leaving Bluetooth, before Pair |
| `05 xx` | — | one passkey keystroke, `xx` = HID usage | `FA 03 04 05 00` after the 6th digit | [passkey entry](#passkey-entry) |

Commands our firmware MUST NOT send `(decided 2026-12-11)`:

| `cmd sub` | Stock meaning | Why not |
|---|---|---|
| `00 00` | radio/power setting `(open)` | unknown effect |
| `00 01 a b` | connection-interval preset `a`/`b` (from a host vendor command) | not needed |
| `00 02 i` | TX-power preset `i` (from a host vendor command) | not needed |
| `00 03` | RSSI query, answered `FA 03 04 08 rssi` | not needed; harmless, allowed on the console only |
| `00 04` | nRF52 System OFF (wakes only on its wake pin) | we never power down |
| `00 05` | (unused by stock) | unknown |
| `00 06 x` | factory test (DUT) enter/exit | factory only; leaves `PB6` low |
| `00 07 00` | reboot the nRF52 into its DFU bootloader | could leave Bluetooth dead |
| `01 01`, `01 03` | none / internal flag `(open)` | unknown |
| `01 05 02` | nRF52 reset | not needed; `PB6` and the address query cover start-up |

Stock's sender drops every command except `03 00` and `04 00` until the nRF52 is present `(stock)`; ours MUST do
the same.

## nRF52 → STM32 (type `04`)

`FA len 04 cmd …`. `cmd` values `(stock: both sides)`:

| Frame | Meaning |
|---|---|
| `FA 02 04 02` | status, no data; ignore |
| `FA 06 04 03 v1 v2 v3 v4` | version, four ASCII hex digits (`30 32 30 31` = `0201`) |
| `FA 08 04 04 a0 … a5` | address, `a0` least significant; shown as `a5:a4:a3:a2:a1:a0`. Sets **present** |
| `FA 03 04 05 x` | passkey mode: `x` = `01` enter, `00` leave; other values ignored |
| `FA 04 04 06 s b` | link state `s`; `b` is meaningful only when `s` = `05` (otherwise stale, ignore it) |
| `FA 04 04 07 d0 d1` | factory-test result; ignore |
| `FA 03 04 08 r` | RSSI, signed dBm; console only |
| `FA 02 04 06` | link-state frame with no state (seen in the nRF52's sender table); ignore |

Link states `s`:

| `s` | Meaning | Our reaction |
|---|---|---|
| `00` | fast advertising | note "advertising" |
| `01` | slow advertising | note "advertising" |
| `02`, `03` | connected (stock treats both alike; the difference is `(open)`) | see [Connected](#connected-and-disconnected) |
| `04` | disconnected | see [Connected](#connected-and-disconnected) |
| `05` | paired mask in `b`: bit 0 = slot 1 … bit 3 = slot 4; upper bits 0 | store the mask |
| `06` | battery request | send [the battery level](#battery-level) |

The nRF52 sends "connected" and "disconnected" twice, about 150 ms apart `(stock: nRF52 side)`; the second copy
changes nothing.

Any well-formed type-`04` frame also counts as **present**, like the address reply `(decided)`.

### Unsolicited frames at nRF52 start

When the nRF52 boots (power-up, wake from System OFF, its own reset) it sends, without being asked: the address
frame, at once the version frame, then a mask frame (`06 05`) `(stock: nRF52 side)`. On some boot paths it first
waits about 300 ms. On the US bench the nRF52 answered nothing for up to 3.6 s after an STM32 reset `(US)`.

## Acknowledgement, timing and retries

Stock's rule: after sending a command it waits 20 ms, then polls up to 16 × 10 ms for **any** complete inbound
frame and gives up silently (no retry, the reply not matched to the request); after `05` it waits 3 ms only
`(stock)`. Ours `(decided 2026-12-11, from the reference's requirements)`:

- One command in flight at a time. After a command, wait for its **matching** reply (same `cmd`; for `06 05` a
  link-state frame with `s` = `05`) for up to 200 ms; other frames arriving meanwhile are handled normally.
- Commands without a reply (`06 06`, `01 xx`, `05`): wait 20 ms before the next command (stock's minimum gap).
- No reply in time: the address query is retried as in start-up; any other query is retried once; commands without
  a reply are never retried. A failure is counted and shown on the console, never fatal.
- After `01 04` and `01 05`, wait 1.5 s before the next command (stock waits 1.5–1.8 s; the nRF52 is busy erasing).
  Stock repeats `01 05` up to 3 times, 1.8 s apart, while the mask still shows a paired slot; ours does the same.
- HID frames never wait and are never retried. They may go out between a command and its reply.
- The nRF52 may be busy up to about 0.2 s after `01 02` on a paired slot or `01 04` (bond erase); frames sent
  meanwhile sit in its receive buffer (64 bytes) `(likely)`. Do not send more than 64 bytes of frames within 200 ms
  after those two commands.

## Start-up

After the steps of [platform.md](platform.md#start-up) (watchdog armed, clocks, USB started) and the matrix
start-up:

1. `USART2` reset, configured (115,200 8N1), receiver running.
2. `PA2`/`PA3` to alternate function 7 (`PA2` idles high from here on).
3. `PB6` low for 10 ms, then released (above). Stock does this before configuring the UART pins and
   before USB `(stock)`; order relative to the UART is not critical `(likely)`.
4. Wait 1,000 ms from the end of step 3 (stock's own wait) while handling any inbound frame.
5. Send `04 00` (address). Repeat every 1,000 ms until the nRF52 is present, for 30 s; then every 5 s, forever. The
   nRF52's boot announcement ends this too. Keys work over USB throughout; nothing waits for Bluetooth.
6. When present: send `03 00` (version) once, then `06 05` (mask).
7. If the output is slot `n` (a BT key pressed before the nRF52 was present) and the mask shows `n` paired, send
   `01 00 n`. Otherwise send `01 06`: the output starts as USB ([Persistence](#persistence)), and the nRF52 may
   otherwise reconnect on its own (stock disconnects a link that comes up while USB is selected) `(decided)`.
8. When the output is a slot, send the battery level once the link is connected.

The firmware never waits for the nRF52 inside the watchdog-fed main loop: all of the above is a state machine
stepped from the main loop.

## Controls

The output changes only on these commands; nothing else (USB plugged or unplugged, a link appearing or dropping)
changes it `(decided, README)`. Every change first releases all keys, buttons and consumer/system usages on the old
output (an all-zero report of each type it had sent), then switches.

| Control | Action on the link | Output afterwards |
|---|---|---|
| Output USB | `01 06` | USB |
| BT `n`, slot paired, already connected on `n` | nothing | slot `n` |
| BT `n`, slot paired, otherwise | `01 00 n` | slot `n` |
| BT `n`, slot not paired (mask bit clear, or mask unknown) | `01 06` | slot `n`, "not paired" (keys go nowhere until paired) `(decided 2026-12-11, user)` |
| Pair `n` | `01 06`, then `01 02 n`; on battery below 4.10 V refused instead (stock refuses too) | slot `n`, pairing |
| Pair (current) | Pair `n` for the last selected slot; slot 1 if none ever | as Pair `n` |
| Battery | nothing on the link; [power.md](power.md#battery-display) | unchanged |

- **Before present:** BT `n` and Pair `n` still change the output; the link command is sent
  once the nRF52 is present (step 7 above).
- **Pairing ends** when a host connects, when another output control is used, or after 180 s without a connection
  (then `01 06`; the output stays slot `n`, "not paired" unless the mask says otherwise) `(decided 2026-12-11, user; stock's
  pairing timeout is about 3 min)`. After a successful pairing, query the mask.
- **Unpairing** has no keycode. Console only, `AT+BTUNPAIR` (below). Stock powers itself off after unpairing; ours
  does not.

### Connected and disconnected

- **Connected** while the output is slot `n` (and pairing or reconnecting on `n`): mark connected; send the battery
  level; key reports start flowing.
- **Connected** while the output is USB: send `01 06` (stock does the same) `(stock)`.
- **Disconnected** while the output is slot `n`: mark not connected; drop any report that would go out; 2 s later
  send `01 00 n` if still disconnected, then again every 30 s while the output stays `n` and the slot is paired
  `(decided 2026-12-11, user; stock's own reconnect timing is (open))`.

### Persistence

**Not stored** `(decided 2026-12-11, user)`: the output is RAM only, and every start-up lands on **USB**, as if
Fn+Ctrl+0 had been pressed (step 7 sends `01 06`). A keyboard started on batteries therefore sends nothing until a
BT key is pressed. The last selected slot (for Pair current) is RAM only too. Stock's own EEPROM bytes stay
untouched.

## Status LEDs

`(decided 2026-12-11, user: Bluetooth status is blue; rapid blink while pairing)`. On the LED of the slot
(LED `n` for slot `n`):

- **Pairing** (Pair `n` until a host connects, the 180 s timeout, or another output control): blue, blinking 4 Hz
  (125 ms on, 125 ms off).
- **Connected** on slot `n` (each new connection while the output is `n`): blue, steady for 2 s, then dark.
- **Output switched** (BT `n` or Output USB pressed, `(decided 2026-12-11, user)`): **white**. BT `n`: LED `n` blinks
  three times (250 ms on, 250 ms off; 1.5 s). USB: LEDs 1, 2, 3, 4 in turn, 150 ms each, once (0.6 s). Pair shows
  the pairing pattern instead. The connected pattern follows once the switch pattern is over.
- Everything else: dark. USB has no pattern apart from the switch.
- Priority: the presence patterns ([vial.md](vial.md#presence-chord)) and the battery display
  ([power.md](power.md#battery-display-control-9)) override these; then output switched, pairing, connected;
  these override ANSI mode's pattern.

## Passkey entry

A host that asks for a passkey during pairing makes the nRF52 send `FA 03 04 05 01` `(stock)`. Then, until
`FA 03 04 05 00`:

- Every key **press** whose keycode resolves to a digit `1`–`0` (usages `0x1E`–`0x27`), a keypad digit
  (`0x59`–`0x62`), Backspace (`0x2A`) or Delete (`0x4C`) is sent as `FD 03 04 05 <usage>` and not as a key report;
  releases send nothing. Other keys are swallowed `(stock forwards keystrokes this way; which keys stock filters is
  (open); the nRF52 ignores all but these)`.
- The nRF52 builds the 6-digit passkey itself (Backspace/Delete remove the last digit) and answers the host after the
  sixth digit, then sends `FA 03 04 05 00` `(stock: nRF52 side)`.
- Leaving Bluetooth, a new Pair, or 60 s without a digit also ends passkey mode on our side.

## Sending HID over Bluetooth

Only while the output is a slot and that slot is connected; otherwise reports are dropped, never queued.

- **Keyboard:** convert the NKRO state to the 6-key report: modifiers as bits; up to six non-modifier usages in press
  order; a seventh simultaneous key is not reported until a slot frees (no error-rollover report) `(decided 2026-12-11, user)`.
  Send on change only. Usages above `0xFF` are never sent.
- **Mouse:** buttons bit 0 left, 1 right, 2 middle, 3 back, 4 forward. Motion and wheel are accumulated and sent at
  most every 10 ms, each field clamped to −127…127 with the excess carried to the next frame; a button change goes
  out at once with whatever motion is pending `(decided 2026-12-11, user)`. Scroll direction and pan as for USB
  ([controls.md](controls.md#scroll-layer)).
- **Consumer** and **system:** the 16-bit usage on press, `00 00` on release.
- At most one frame per type per 2 ms (UART capacity is about 11 bytes per ms).

## Battery level

Send `06 06` with the battery voltage in centivolts, 16-bit big-endian `(stock)`:

- value = the latest measurement ([power.md](power.md#battery-measurement)), truncated to whole centivolts;
  `600` (6.00 V) whenever VBUS is present (`PC5` high) `(stock)`;
- sent on a battery request (link state `06`), on every new connection, and when the measurement moves into
  another band (≥ 4.61 V, 4.41–4.60, 4.11–4.40, ≤ 4.10, or VBUS) `(stock sends on band changes)`.

The nRF52 turns it into the BLE battery percentage: above 460 → 100 %, above 440 → 15 %, above 410 → 5 %,
otherwise 0 % `(stock: nRF52 side)`.

## Stock behaviour we do not copy

- Automatic pairing at start-up when no slot is paired, and automatic switching to USB when the last slot is
  unpaired (README, difference 1).
- Power-down after unpairing, after clearing all bonds, when pairing on a low battery, on battery thresholds and on
  idle timers ([power.md](power.md); README, differences 2 and 3).
- Clearing all bonds from a key chord; factory test; nRF52 DFU; connection-interval and TX-power commands.

## Console (testing, SW2 diagnostics)

`AT+BTSTAT` → `+BTSTAT: present=<0|1> version=<4 chars|none> output=<USB|BT1..BT4> link=<idle|advertising|
connected|pairing|notpaired> mask=<hex digit> passkey=<0|1> rx_frames=<n> rx_dropped=<n> rx_errors=<n>
cmd_timeouts=<n>`; `AT+BTADDR` → `+BTADDR: <a5>:<a4>:<a3>:<a2>:<a1>:<a0>` (only to the console, never logged to the
repository); `AT+BT=<USB|1..4>`, `AT+BTPAIR=<1..4>` act exactly like the controls; `AT+BTUNPAIR=<1..4|ALL>` sends
`01 04 n` or `01 05 01 01` (needs the user's OK on hardware, like any change to the keyboard's state);
`AT+BTRSSI` sends `00 03` and prints `+BTRSSI: <dBm>`.

## Edge cases

- nRF52 never present: Bluetooth controls change the output only; nothing else breaks.
- A frame type the parser drops (`01`–`03`, `06` from the nRF52) is counted, not fatal.
- The nRF52 resets while we run (its boot announcement arrives unasked): treat it as a fresh start from step 6.
- Link-state frames do not say which slot connected (`b` is stale). Like stock, ours assumes the slot of the last
  `01 00` or `01 02` it sent.
- USB unplugged while the output is USB: nothing changes (keys go nowhere). USB plugged while the output is a slot:
  nothing changes; keys keep going over Bluetooth.

## nRF52 emulator model (for QEMU and host tests)

An emulator that behaves as follows is enough for every test vector here. It answers on its TX line with the
framing above, at 115,200 baud.

- **Boot:** silent for `T_boot` (default 50 ms, configurable up to 4 s), then sends address, version, mask.
  Triggered by power-up, by a `PB6` low level of ≥ 1 ms while "off", or by `01 05 02`.
- **State:** address (invented, e.g. `A1 B2 C3 D4 E5 C6`), version `0201`, paired mask (4 bits), current slot,
  link (`idle`, `advertising`, `connected`), passkey digit buffer.
- `03 00`, `04 00`, `06 05` → replies as in the tables, within 1 ms. `06 06` → store; no reply.
- `01 00 n`: if slot `n` is paired → `06 00` (advertising), then after `T_conn` (default 300 ms) `06 02` twice
  150 ms apart; if not paired → nothing.
- `01 02 n`: clear bit `n−1`; `06 00`; then on a scripted "host pairs" event: set bit `n−1`, `06 02` twice, mask.
  A scripted "host wants a passkey" sends `05 01`; six digits via `05 xx` then send `05 00` and connect.
- `01 04 n`: clear bit; after 100 ms send the mask. `01 05 0x` (x = 0 or 1): clear all; mask.
- `01 06`: if connected → `06 04` twice 150 ms apart; link `idle`.
- HID frames: recorded with a timestamp; ignored when not connected.
- A scripted "battery request" sends `06 06 xx`. Any other input is ignored.

## Test vectors

All addresses below are invented. Bytes in wire order.

1. Version: `FD 03 04 03 00` → `FA 06 04 03 30 32 30 31` (`0201`) `(US observed)`.
2. Address: `FD 03 04 04 00` → `FA 08 04 04 A1 B2 C3 D4 E5 C6`; displayed `C6:E5:D4:C3:B2:A1`; **present**.
3. Mask: `FD 03 04 06 05` → `FA 04 04 06 05 03`: slots 1 and 2 paired.
4. Battery 4.37 V: `FD 05 04 06 06 01 B5`; on USB: `FD 05 04 06 06 02 58` (600).
5. BT 3 (paired): `FD 04 04 01 00 03`; emulator: `FA 04 04 06 00 xx`, then `FA 04 04 06 02 xx` twice.
6. Pair 2: `FD 03 04 01 06`, ≥ 20 ms later `FD 04 04 01 02 02`.
7. Output USB: `FD 03 04 01 06`.
8. Unpair 4: `FD 04 04 01 04 04`; clear all: `FD 05 04 01 05 01 01`.
9. Keyboard, `a` pressed then released: `FD 09 01 00 00 04 00 00 00 00 00`, `FD 09 01 00 00 00 00 00 00 00 00`;
   Shift+`a`: `FD 09 01 02 00 04 00 00 00 00 00`.
10. Seven keys pressed in order `a s d f g h j` (NKRO) → report keys `04 16 07 09 0A 0B`; releasing `s` → `04 07 09
    0A 0B 0D`.
11. Mouse, dx +5, dy −3: `FD 06 02 00 05 FD 00 00`; left button down: `FD 06 02 01 00 00 00 00`. Accumulated dx +300
    over 10 ms → frames carrying +127, +127, +46 on three successive 10 ms ticks.
12. Play/Pause (`0x00CD`): `FD 03 03 CD 00`, release `FD 03 03 00 00`. System power down: `FD 03 06 81 00`, release
    `FD 03 06 00 00`.
13. Passkey: in `FA 03 04 05 01`; typing `1 2 Backspace 2 3 4 5 6` sends `FD 03 04 05 1E`, `…1F`, `…2A`, `…1F`,
    `…20`, `…21`, `…22`, `…23` and no key reports; in `FA 03 04 05 00`; the next key is a normal report.
14. Parser: `00 FA 00 FA 06 04 03 30 32 30 31` → one version frame (the first `FA 00` is dropped, hunting resumes at
    `FA`). `FA 06 04 03 30 32` then 6 ms silence then `FA 03 04 05 01` → only the passkey frame. `FA 04 07 01 02 03`
    → dropped (type `07`), counted.
15. Presence gating: before any address reply, BT 2 sends nothing but `FD 03 04 04 00` (once a second); after `FA 08
    04 04 …` arrives: `FD 03 04 03 00`, `FD 03 04 06 05`, then `FD 04 04 01 00 02` if the mask has bit 1.
16. Start-up timing (emulator `T_boot` 50 ms): `PB6` low for 10 ms; the first `FD 03 04 04 00` no earlier than
    1,000 ms after its release; with `T_boot` 3.6 s the address arrives unasked and ends the retries.
17. **Unverified, hardware, needs the user's OK:** with stock-paired slot 1, our firmware on USB power, `AT+BT=1`
    connects to that host and typing reaches it; `AT+BTSTAT` shows `present=1 version=0201`.
