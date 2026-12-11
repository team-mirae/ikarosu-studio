# Pointing stick

## Purpose

The pointing stick between G, H and B: how to power it, talk to it over its PS/2 link, start it, read its movement
packets and turn them into the deflection `r` and direction that [controls.md](controls.md) turns into pointer
motion or scrolling. It also covers what the driver does when the stick is missing or misbehaves. Sensitivity
levels, the acceleration curve, the Scroll layer and natural scrolling/pointing are in controls.md. This file fixes
their stick-side inputs: full scale and the starting top speed `M`.

Sources: PFU's stock JIS firmware B2.09, read by disassembly (`(stock)`). It drives the stick with QMK's
interrupt-driven PS/2 host and PS/2 mouse code, plus PFU's own filtering, transfer function and orientation
setting. The reference project names the pins and driver but never ran the stick `(US: not exercised)`. General PS/2
mouse protocol facts come from the public PS/2 mouse/keyboard protocol descriptions and IBM's TrackPoint engineering
specification. They are tagged `(likely)`: nobody has measured this stick yet.

## Pins and electrical

| Pin | Role | Electrical | Confidence |
|---|---|---|---|
| `PA1` | stick power enable, **active low**: low = stick powered | open-drain output; external pull-up holds it high (off) when released | `(stock; US survey)` |
| `PB5` | PS/2 clock | open-drain; read as input with no internal pull; external pull-up | `(stock; US survey: high under both pulls)` |
| `PB4` | PS/2 data | as `PB5` | `(stock; US survey)` |

- Both PS/2 lines are wired-AND: either side may pull a line low, and nobody ever drives one high. The firmware MUST
  only ever drive `PB4`/`PB5` low (open-drain output with the output bit low) or release them (open-drain output bit
  high, or input with no pull). Push-pull on either line is forbidden `(decided)`.
- Internal pull-ups are not needed `(stock: none used)`. On the US unit both lines read high under the internal
  pull-down with the stick unpowered `(US)`. So the external pull-ups sit on a rail that is live while the stick is
  off `(likely)`, and an idle, released bus reads high whether the stick is on or off.
- `PA1` follows [pins.md](pins.md)'s mode-change rule: set the output bit high (released) before switching the pin to
  open-drain output, then drive it low to power the stick.
- Clock edges: stock uses an interrupt on the **falling** edge of `PB5` (EXTI line 5) `(stock)`. Line 5 shares
  its NVIC vector with lines 6–9 (`EXTI9_5`) per RM0394. Nothing else we use is on lines 6–9 today.
- Our core runs at 16 MHz from HSI16 with a 1 ms SysTick (platform decision in the keyboard firmware). Stock runs at
  80 MHz. Timing below is given in microseconds, not in cycles or ticks.

## Power and start-up

### Stock `(stock)`

1. Board start-up releases `PA1` (stick off) early ([pins.md](pins.md#what-stock-sets-up-before-the-first-scan)).
2. Later in start-up, if the stick is enabled in stock's settings (default on), stock powers it:
   - interrupt on `PB5` falling edges enabled;
   - `PA1` driven low;
   - wait 200 ms;
   - PS/2 host start: both lines released, edge interrupt armed;
   - wait 1 s (10,000 ticks of stock's 10 kHz OS tick);
   - the initialization sequence below, then "enable data reporting" a **second** time;
   - the receive queue emptied.
3. For about 120 ms after the power-on timestamp (nominal, taken before the 1 s wait, so normally already over), each
   packet is dropped and the queue emptied.
4. **Off** (disable in settings, USB suspended more than 5 s, sleep entry): "disable data reporting" (`F5`), edge
   interrupt off, `PA1` released.

### Ours `(decided)`

1. At start-up, before the stick is powered: `PB4` and `PB5` released (inputs, no pull, or open-drain high), `PA1`
   released (stick off).
2. After USB and the watchdog are up (never before the failsafe paths of [failsafe.md](failsafe.md) are armed):
   arm the falling-edge interrupt on `PB5`, then drive `PA1` low.
3. Wait **1.2 s** after `PA1` goes low (stock's 200 ms + 1 s). A PS/2 device runs its own self-test at power-on and
   may send `AA 00` spontaneously during this time `(likely)`. Anything received in this window is discarded.
4. Run the initialization sequence below.
5. The stick stays powered from then on. `PA1` is released again only by an explicit re-initialization (power
   cycle, below) or a fatal fault (below). Never for sleep or suspend: we never sleep (REENGINEER.md, "Decided";
   [platform.md](platform.md#no-power-saving-decided)).

All waits are non-blocking: the driver is a state machine stepped from the main loop (and its interrupt). Typing,
USB, Bluetooth and the watchdog feed carry on through the whole start-up of the stick.

## PS/2 link

Standard PS/2 (AT) serial protocol `(stock: QMK's PS/2 host; likely: the stick is a standard PS/2 device)`. The
device always generates the clock. One frame carries one byte as 11 bits (device to host) or 12 clocks (host to
device, the last being the device's acknowledge):

| Bit | Value |
|---|---|
| start | 0 |
| data 0–7 | the byte, **least significant bit first** |
| parity | **odd**: set so that data bits + parity hold an odd number of ones |
| stop | 1 |
| ack (host to device only) | 0, driven by the device |

### Device to host

- The device puts each bit on data while clock is high and pulls clock low. **The host reads data on each falling
  edge of clock**: data is stable for the whole low phase. The 11 falling edges are start, d0…d7, parity, stop
  `(stock: samples data in the falling-edge interrupt)`.
- A frame is valid only if start = 0, parity is odd over d0…d7 + parity, and stop = 1 `(stock: the same three checks)`.
- The host inhibits the device by holding clock low. A device that sees clock held low before its 11th clock edge
  aborts and resends the whole byte later `(likely, PS/2 general)`. The host MUST NOT hold clock low except to send
  a command (below) `(decided)`.
- The interrupt MUST read data within **20 µs** of the falling edge `(decided)`: the low phase is at least 30 µs.
  So the `PB5` interrupt MUST NOT be held off longer than that. Give it a priority above USB and keep its
  handler to sampling one bit and, after a whole frame, queuing one byte. At 16 MHz, 20 µs is 320 cycles.

### Host to device

1. Stop accepting received bits (mask or ignore the edge interrupt), and reset the receive frame state.
2. **Inhibit:** pull clock low for at least **100 µs** `(stock: 100 µs nominal; PS/2 general: ≥100 µs)`.
3. **Request to send:** pull data low (this is the start bit), then release clock.
4. The device starts clocking: it pulls clock low within **15 ms** `(likely, PS/2 general)`.
5. For each of d0…d7 and then parity: **while clock is low**, set data (release for 1, pull low for 0). The device
   samples on the rising edge. Then wait for clock to go high and low again.
6. **Stop bit:** release data. Wait for the next clock cycle.
7. **Ack:** the device pulls data low for one more clock cycle. The host waits for data low, then for clock and data
   both released (idle).
8. Re-enable reception, then wait for the device's reply byte (normally `FA`).

A whole host-to-device frame, from the first device clock to the ack, takes at most **2 ms** `(likely, PS/2
general)`.

Stock does the same, with two differences `(stock)`. It times its waits by counting polls of the clock pin (each
wait is roughly tens to about 150 µs at 80 MHz, so it expects the stick to start clocking far sooner than the 15 ms
the standard allows). And it checks only the clock line, never data, for the ack. It works with this stick, so the
stick starts clocking well within 0.2 ms of the request to send `(likely)`.

Sending blocks the CPU only between edges. With the limits below, a single command costs at most about 17 ms of
wall time. It MAY be done as a busy-wait in the main loop (only at initialization, never in steady state), or
interrupt-driven, edge by edge. Either way the total MUST stay bounded by the timeouts below `(decided)`.

### Timing limits

| Item | Limit | Source |
|---|---|---|
| Clock frequency, device generated | 10–16.7 kHz (period 60–100 µs) | `(likely, PS/2 general)` |
| Clock high and clock low phases | 30–50 µs each | `(likely, PS/2 general)` |
| Data valid before falling edge (device to host) | ≥ 5 µs | `(likely, PS/2 general)` |
| Host sample after falling edge | ≤ 20 µs | `(decided)` |
| Inhibit before request to send | ≥ 100 µs (we use 110–200 µs) | `(stock; PS/2 general)` |
| Request to send → first device clock | ≤ 15 ms, else send failed | `(likely, PS/2 general; decided as our timeout)` |
| Each clock edge during host-to-device | ≤ 250 µs after the previous one, else send failed | `(decided)` |
| Whole host-to-device frame | ≤ 2 ms | `(likely, PS/2 general)` |
| Reply after a command (`FA`, or `FE`/`FC`) | ≤ 25 ms, else no answer | `(likely: PS/2 says 20 ms; decided: 25 ms)` |
| `AA` after `FA` of a reset | ≤ 1,000 ms | `(decided; PS/2 general: self-test takes about 300–750 ms)` |
| Gap between falling edges inside a received frame | ≤ 250 µs; a longer gap ends the partial frame | `(decided)` |
| Gap between bytes inside a movement packet | ≤ 5 ms; a longer gap ends the partial packet | `(decided)` |

Stock waits only about 3 ms for each reply byte (three 1 ms tries) and never checks what came back `(stock)`.
**How quickly this stick sends `FA`, `AA` and its ID after a reset is `(open)`.** Our longer limits work either way.

## Error recovery `(decided)`

- **Receive frame error** (start bit 1, parity wrong, stop bit 0, or an edge gap over 250 µs): drop the byte, reset
  the frame state, and drop the movement packet being assembled. Count it (console). Do not send Resend (`FE`).
  Stock does not either, and the next packet (10 ms later) supersedes the lost one.
- **Receive queue:** the interrupt puts whole bytes in a queue of at least 32 bytes, and the main loop takes them out.
  On overflow, empty the queue and drop the partial packet. Stock does the same with a 254-byte queue `(stock)`.
- **Send failure** (no clock within 15 ms, an edge late, no ack): release both lines, re-enable reception, and
  count the command as unanswered.
- **Reply `FE` (resend) to a command:** send the same byte again, up to 2 more times. **`FC` (error)** or no reply:
  the command failed.
- **Interrupt storm:** if more than 2,000 receive frame errors happen within one second, or edges keep arriving with
  no valid byte for one second, power the stick off and treat it as failed (see "Absent or failing stick"). A floating
  or noisy clock line must never starve the main loop.

## Initialization

### What stock sends `(stock)`

| Step | Host sends | Stock expects / reads | Checked? |
|---|---|---|---|
| 1 | `FF` (reset) | one reply byte (the ack, `FA`) | no, only logged |
| 2 | (nothing) | one byte, the self-test result (`AA`) | no |
| 3 | (nothing) | one byte, the device ID (`00` for a standard mouse) | no |
| 4 | `F4` (enable data reporting) | `FA` | no |
| 5 | `F4` again (stock's power-on routine adds it) | `FA` | no |

That is all stock ever sends: `FF`, `F4`, and `F5` (disable data reporting, when it turns the stick off). **Stock
sends no Set Sample Rate (`F3`), no Set Resolution (`E8`), no Set Scaling (`E6`/`E7`), no Set Stream/Remote Mode
(`EA`/`F0`), and no TrackPoint `E2` commands** (sensitivity, inertia, press-to-select). It also never sends Read
Secondary ID (`E1`). So the stick runs at its power-on defaults: stream mode, 100 reports/s, 4 counts/mm, 1:1
scaling `(likely: PS/2 defaults after reset)`. Whether the module is an IBM/Lenovo TrackPoint controller is `(open)`.
Its device ID is read by stock but not used.

### Ours `(decided)`

Send only what stock sends, so that stock's calibration (full scale, speeds, below) carries over:

1. `FF` → wait ≤ 25 ms for `FA`, then ≤ 1,000 ms for `AA`, then ≤ 25 ms for the ID byte. Record the ID (console).
   - `FA` then `AA` = success (any ID accepted).
   - A self-test failure code (`FC`) instead of `AA`, or no `FA`/`AA`, means the attempt failed.
2. `F4` → wait ≤ 25 ms for `FA`. No `FA` = attempt failed.
3. Discard every byte received in the next 100 ms (stock discards motion for its first ~120 ms), then start packet
   assembly at a packet boundary.

The driver MUST NOT send `E2`, `E1`, `F3`, `E8` or any other command at initialization. A later version may add a
TrackPoint probe on the console only, never at start-up.

## Movement packets

Standard 3-byte PS/2 mouse packet in stream mode `(stock: QMK's 3-byte decode; no scroll wheel extension enabled)`:

| Byte | Bits |
|---|---|
| 0 | bit 0 left button, bit 1 right button, bit 2 middle button, **bit 3 always 1**, bit 4 X sign, bit 5 Y sign, bit 6 X overflow, bit 7 Y overflow |
| 1 | X movement, low 8 bits |
| 2 | Y movement, low 8 bits |

- X and Y are 9-bit two's complement: `dx` = byte 1, minus 256 if the X sign bit is set; `dy` likewise from byte 2
  and the Y sign bit. Range −256…+255. In the device's own frame, +X is the device's right and +Y is the device's
  forward (away) direction `(likely, PS/2 general)`. On this keyboard the module is turned round: see "Axis
  orientation".
- In stream mode the device sends a packet only when there is movement or a button change. It sends nothing while
  the stick is at rest `(likely)`. Whether this stick also sends all-zero packets is `(open)`. They are harmless.

### Assembly and resynchronisation `(decided)`

- A byte with bit 3 clear can never start a packet: while waiting for byte 0, such a byte is discarded.
- Bytes 1 and 2 must each arrive within 5 ms of the previous byte. Otherwise the partial packet is dropped and the
  late byte is treated as a new byte 0 candidate (subject to the bit-3 rule).
- At about 100 reports/s, packets are about 10 ms apart, and one 3-byte packet takes about 3 ms on the wire
  `(likely)`. So a misaligned stream resynchronises at the next pause between packets.
- **Self-reset detection:** byte 0 = `AA` followed by byte 1 = `00` means the stick has reset itself (brown-out, ESD)
  and is no longer reporting `(likely, as other PS/2 hosts treat it)`. Drop it and send `F4` again (one try, as in
  step 2 of initialization). If that gets no `FA`, run a full re-initialization (below). A real movement packet can
  never start `AA`, because `AA` has the Y overflow bit set.

### Validity filter

| Condition | Action | Confidence |
|---|---|---|
| X or Y overflow bit set | drop the packet | `(decided)` |
| `|dx|` > 80 or `|dy|` > 80 | drop the packet (glitch) | `(decided)`. Stock drops a packet whose X or Y byte, read as a signed 8-bit value, is above +80 `(stock)`. It applies this to the positive side only (likely an oversight); we apply it to both |
| otherwise | accept | |

Stock also clamps each axis to ±80 after this filter `(stock)`. Under our filter that clamp never acts.

## Axis orientation

Stock's orientation setting, default 0, maps the stick's PS/2 `(dx, dy)` to the USB HID mouse report (+X right,
**+Y down**) as follows `(stock)`:

| Stock orientation | HID X | HID Y |
|---|---|---|
| **0 (default)** | **−dx** | **+dy** |
| 1 | +dy | +dx |
| 2 | +dx | −dy (the plain PS/2 mapping) |
| 3 | −dy | −dx |

So with stock defaults, the module's own axes are turned 180° against the keyboard. **Pushing the stick to the
right makes `dx` negative, and pushing it away from you makes `dy` negative** `(stock mapping; likely physical: the
module is mounted rotated 180°)`. Our mapping, fixed, no orientation setting `(decided)`:

- pointer X (right +) = **−dx**
- pointer Y (down +, HID convention) = **+dy**, i.e. "up/away" = −dy

The deflection direction handed to controls.md is the direction of (pointer X, pointer Y). Natural pointing
([controls.md](controls.md)) reverses both,
after this mapping. For the Scroll layer, "push away" (pointer Y < 0) = scroll up, "push right" (pointer X > 0) =
scroll right, as controls.md says.

## Report rate, magnitude, deflection and full scale

- **Report rate:** 100 reports/s while moving `(likely: PS/2 default; stock never changes it)`. The real interval is
  `(open)`; the console measures it.
- **Magnitude** of one accepted packet: `m = sqrt(dx² + dy²)` in counts per report. Stock uses exactly this polar
  magnitude, and the angle `atan2`, as the input of its transfer function `(stock)`.
- **Full scale: 45 counts per report** `(decided, from stock)`. Stock's transfer function rises with `m` up to 45 and
  is flat beyond it (detail below), so stock treats `m` ≥ 45 as a full push. Deflection `r = min(1, m / 45)`.
- **Holding `r` between packets** `(decided)`: the stick sends nothing at rest, so `r` from the last packet holds for
  **15 ms** (1.5 nominal report intervals) and then drops to 0, clearing the remainder as at the dead zone. Each
  new packet replaces `r` and the direction. A packet with `dx` = `dy` = 0 sets `r` = 0 at once. To be tuned with the
  measured report interval (hold = 1.5 × interval).
- Counts emitted to the host follow controls.md (1 kHz, fractional remainder carried).

### Stock's transfer function, for reference and calibration `(stock)`

Stock applies, per accepted packet (after its own one-packet latency, which we do not copy):

- gain `G` = the speed setting (default **10**; keys step it by ±2 between 4 and 58; preset keys set 10, 24, 38,
  52 or 100);
- `f(m)` = 1.08 × (m / 40)^(10/3) for 0 < m ≤ 40; = 0.027 × (40 + 5 × ((m − 40) / 5)^0.9901) for 40 < m ≤ 45;
  = 1.215 for m > 45;
- output per packet = `G × f(m)` counts along the stick's direction, with fractional remainders carried per axis;
  then clamped to ±127 per report.

At the default speed 10, a full push gives 12.15 counts per report, about **1,215 counts/s** at 100 reports/s
`(likely: depends on the real report rate)`. Speed 4 gives about 486 counts/s, speed 58 about 7,047 and speed 100
about 12,150.

### Starting top speed `M` `(decided, proposal: tune on hardware)`

**`M` = 1,200 counts/s at level 5.** Reasoning: level 5 then matches stock's out-of-the-box top speed (≈1,215), and
our ten levels (×0.25 … ×5.657) span 300 … 6,788 counts/s. That is the range stock's own faster/slower keys cover
(486 … 7,047). With full scale 45, our acceleration curve also follows stock's at light pushes: at `m` = 20,
ours gives ≈98 counts/s and stock ≈107. mousemaster's 8,000 is in screen points per second for a different stick,
with no OS acceleration on top, so it does not carry over. Both 45 and 1,200 are starting values for the user's
hardware check.

**Scroll-layer note `(open)`:** with this `M`, controls.md's scroll factor 0.4 gives up to about 480 wheel steps/s at
full push. Stock gives one wheel step per 50 output counts, about 24 steps/s at its default speed. The factor in
[controls.md](controls.md#scroll-layer) needs re-tuning (stock's ratio is 0.02).

## The stick's own buttons

- Byte 0 bits 0–2 report left/right/middle. A TrackPoint-style controller sets "left" on a press-to-select tap
  `(likely)`.
- Stock keeps only the left bit, and uses it only when its "tap" setting is on (default **off**). By default the
  stick's buttons are ignored, and the buttons come only from the keys under the space bar `(stock)`.
- **Ours: the left bit is a key** `(decided 2026-12-11, user)`: the tap presses and releases the virtual matrix
  position (7,7) ([matrix.md](matrix.md#virtual-positions)), so it is mappable like any key (Vial). Defaults
  ([keymap.md](keymap.md)): nothing; with Fn2 held, mouse button 3 (middle) `(decided 2026-12-11, user)`. The bit is read from every
  complete packet (motion or not, filtered or not); a held tap is released when the stick is powered off or
  re-initialized. The right and middle bits are ignored. Whether this stick sends taps with no configuration is
  `(likely)`: stock never configures it and reads the same bit for its tap setting.

## Absent or failing stick `(decided)`

The stick MUST NEVER block typing, USB, Bluetooth, the console or the failsafe paths:

- No wait in the stick driver holds the main loop longer than one PS/2 command (≤ ~17 ms, initialization only). In
  steady state the driver only takes bytes from the queue.
- The watchdog is fed by the main loop as [failsafe.md](failsafe.md) says, never from the stick driver. A stuck stick
  cannot keep a hung image alive, and a missing stick cannot starve the feed.
- **Initialization attempt failed** (no `FA`, no `AA`, `FC`, send failure): release `PA1` (power off), wait 500 ms,
  power on, wait 1.2 s, try again. After 3 failed attempts the stick is **absent**: `PA1` released, edge interrupt
  off, `PB4`/`PB5` released. Then one new attempt (power on, full sequence) every 10 s, forever, at no cost to the
  rest of the firmware.
- While absent, the pointer and Scroll layer simply produce no motion. The thumb mouse buttons still work.
- An absent stick and a silent stick look the same in stream mode, because nothing comes at rest. The driver does no
  periodic polling of a working stick.
- **Fatal fault** (interrupt storm, above): as absent, with the 10 s retry.

## Re-initialization and hot-plug

- The stick sits on an internal cable. Hot-plug is not a use case, but the 10 s retry covers a re-seated cable or a
  stick that comes back.
- A **re-initialization** is: edge interrupt off, `PA1` released, both lines released, wait 500 ms, then the power
  and start-up sequence above. It runs on self-reset detection when `F4` fails, on the console command below, and in
  the absent retry.
- Selecting an output (USB, Bluetooth), changing layers or profiles, and sensitivity or acceleration changes never
  re-initialize the stick. They act after the stick driver.

## Sleep, suspend and outputs

- We never sleep, never power the stick down for idle, and never lower clocks `(decided)`. Stock powers the stick
  off after more than 5 s of USB suspend and on sleep entry; we do not.
- While the selected output cannot take reports (USB suspended, Bluetooth not connected), the driver keeps reading
  packets and discards the motion. Nothing accumulates, and the remainders are cleared. Motion never wakes the host
  (no remote wake-up, [console.md](console.md)).
- Motion goes to the selected output only (no automatic switching, [controls.md](controls.md#output-and-bluetooth-09-40)).

## Console (testing) `(decided)`

Diagnostic console only, keyboard firmware with DIP SW2 on ([console.md](console.md)):

- `AT+STICKINFO` → `+STICKINFO: state=<off|starting|ready|absent> id=<2 hex or -> attempts=<dec>
  packets=<dec> dropped=<dec> errors=<dec> interval_ms=<dec> max_m=<dec>`, then `OK`. `dropped` counts filtered
  and resync-dropped packets; `errors` counts frame errors; `interval_ms` is the median interval between packets over
  the last second of motion; `max_m` is the largest `m` since the last `AT+STICKINFO`, and reading clears it. Used to
  confirm full scale (push hard: `max_m` should reach about 45) and the report rate.
- `AT+STICKRAW=<ms>` (1–10,000): for that long, prints each accepted packet as `+STICKRAW: <dx>,<dy>` (signed
  decimal, the stick's own frame before orientation), then `OK`. Read-only.
- `AT+STICKRESET`: runs a re-initialization, replies `OK` at once. It drives `PA1` and the PS/2 lines, so it is
  used on hardware only with the user's OK, like any build that changes stick behaviour.

## What stock does that we deliberately do not copy

- Its orientation setting (4 values); we fix orientation 0.
- Its tap setting (stick left button); we ignore the stick's buttons.
- One-packet output latency and the 10 kHz-tick-scaled waits.
- Positive-only glitch filter; ours is symmetric.
- Unchecked reset replies and the double `F4`; we check replies and send `F4` once (plus the self-reset recovery).
- Turning the stick off on suspend and sleep.

## Open items

- The stick's identity: plain PS/2 mouse or IBM/Lenovo TrackPoint controller, and its device ID byte. `AT+STICKINFO`
  shows the ID. A TrackPoint probe (`E1`) is not part of this spec.
- How quickly it answers `FF` with `FA`, `AA` and the ID, and how soon it starts clocking after a request to send.
- The real report interval (assumed 10 ms), whether it sends all-zero packets at rest, and its largest `m` at a
  hard push (full scale assumed 45 from stock's curve).
- `M` = 1,200 and full scale 45 are proposals to tune on hardware.
- Scroll factor 0.4 in controls.md (see above).
- Whether the `PB4`/`PB5` pull-ups are on an always-on rail on the JIS unit (US survey only).

## Test vectors

Bit level (from the protocol; **unverified** on this stick):

1. Parity (odd): `FF` → 1; `F4` → 0; `F5` → 1; `FA` → 1; `AA` → 1; `00` → 1; `08` → 0; `FE` → 0.
2. Device sends `FA`: data line at the 11 falling edges = `0` (start), `0 1 0 1 1 1 1 1` (d0…d7), `1` (parity),
   `1` (stop) → byte `FA`, valid.
3. Same frame with parity `0` → frame error, byte dropped, error count +1.
4. Host sends `F4`: start `0`, data `0 0 1 0 1 1 1 1`, parity `0`, stop `1`, then the device pulls data low for the
   ack.

Initialization transcript, expected (**unverified**; host `→`, stick `←`):

5. `PA1` low; 1.2 s, anything received discarded; `→ FF`; `← FA`; `← AA`; `← 00` (ID, assumed); `→ F4`; `← FA`;
   100 ms discard; `state=ready`.
6. Stick absent: `→ FF` gets no clock within 15 ms (send failure) → power off 500 ms, on, 1.2 s, retry; after 3
   attempts `state=absent attempts=3`. Typing works throughout, and the `PA1` low windows are separated by ≥ 500 ms.

Packet decode (byte strings in wire order; `dx`, `dy` in the stick's frame; X/Y = our pointer, HID convention):

7. `08 00 00` → dx 0, dy 0 → `r` = 0.
8. `18 FB 05` → X sign set: dx −5, dy +5 → X +5 (right), Y +5 (down): the user pushed right and toward themselves.
9. `28 03 F6` → Y sign set: dx +3, dy −10 → X −3, Y −10: away from the user, slightly left.
10. `09 00 00` → left button bit set, ignored → no motion, no button.
11. `08 51 00` → dx +81 > 80 → dropped. `18 AF 00` → dx −81 → dropped.
12. `48 10 00` → X overflow → dropped.
13. Stream `03 18 FB 05`: `03` has bit 3 clear and is discarded, then `18 FB 05` decodes as vector 8.
14. Stream `18 FB`, 6 ms silence, `08 02 01` → the partial packet is dropped; `08 02 01` → dx +2, dy +1 → X −2, Y +1.
15. Stream `AA 00` at a packet boundary → self-reset: `→ F4`, `← FA`; no motion produced.

Deflection and speed (full scale 45, `M` = 1,200, level 5, acceleration on, curve of controls.md; **unverified,
depend on the proposals**):

16. `dx` −27, `dy` +36 → `m` = 45 → `r` = 1.0 → v = 1,200 counts/s.
17. `dx` +3, `dy` −4 → `m` = 5 → `r` ≈ 0.111 → v ≈ 0.50 counts/s (stock at speed 10: ≈ 1.1).
18. `m` = 20 → `r` ≈ 0.444 → v ≈ 98.2 (stock ≈ 107.1). `m` = 22.5 → `r` = 0.5 → v ≈ 167.0. `m` = 30 → v ≈ 665.1
    (stock ≈ 414.0). `m` = 33.75 → `r` = 0.75 → v = 1,200.
19. `m` = 2.7 → `r` = 0.06 (dead zone) → v = 0, remainder cleared.
20. Acceleration off, same `M`: `V_lin` ≈ 333.96, so `r` = 0.5 gives ≈ 167.0 counts/s in both modes.
21. Hold: one packet with `m` = 45 and then silence → motion at 1,200 counts/s for 15 ms (18 counts), then none.

Hardware (needs a build with the stick driver and the user's OK):

22. `AT+STICKINFO` after start-up: `state=ready`; pushing hard for 2 s then reading gives `max_m` near 45 and
    `interval_ms` near 10.
23. Pushing away from you moves the pointer up; pushing right moves it right (vectors 8 and 9 on the wire, checked
    with `AT+STICKRAW`).
