# Key matrix

## Purpose

Turn the physical switches (69 keys, 3 thumb buttons, 6 DIP switches) into debounced key states at matrix
positions, which the keymap ([keymap.md](keymap.md)) turns into keycodes. Gesture-pad actions enter at virtual
positions of the same matrix (pad-driver spec, later).

## Matrix

8 rows × 15 columns `(stock)`; pins in [pins.md](pins.md#key-matrix). Rows 0–6 are scanned; row 7 has no pin and
is virtual. Diodes point column → row.

### Positions

Physical layout: the HHKB Professional HYBRID JIS layout, plus three thumb buttons under the space bar and the
pointing stick between G, H and B. Key names below are the JIS legends. Matrix positions come from the stock JIS
keymap in the EEPROM ([eeprom.md](eeprom.md)): each stock keycode was matched to the Hybrid JIS key that sends it,
and keys in each row are assumed to run left to right with the column number `(JIS: EEPROM; wiring unverified)`.

| Physical row | Keys, left to right, as (row, column) |
|---|---|
| Top | Esc (0,0), 1–0 (0,1)–(0,10), `-` (0,11), `^` (0,12), `¥` **(1,14)**, BS (0,14) |
| 2nd | Tab (1,0), Q–P (1,1)–(1,10), `@` (1,11), `[` (1,12), Enter **(2,14)** |
| 3rd | Ctrl (2,0), A–L (2,1)–(2,9), `;` (2,10), `:` (2,11), `]` (2,12) |
| 4th | Shift (3,0), Z–M (3,1)–(3,7), `,` (3,8), `.` (3,9), `/` (3,10), `ろ` (3,11), ↑ (3,12), Shift (3,13) |
| Bottom | Fn (4,0), 半角/全角 (4,1), ◇ (4,2), Alt (4,3), 英数 (4,4), Space (4,5), かな (4,6), カタカナ (4,7), Alt (4,9), Fn (4,10), ← (4,11), ↓ (4,12), → (4,13) |
| Thumb | left (5,4), middle (5,5), right (5,6) |

69 keys + 3 thumb buttons. Notes:

- **(0,13)** holds Delete in the stock keymap but has no key in the Hybrid JIS layout: a phantom position, like the
  US board's spare Delete/Backspace pair `(likely; unverified)`. It may turn out to be BS, with (0,14) the phantom;
  the stock Fn layer (BS ↔ Delete swapped between the two) does not settle it.
- **¥ at (1,14)** and **Enter at (2,14)** sit in matrix rows that differ from their physical rows `(unverified)`.
- Unused positions: (1,13), (2,13), (3,14), (4,8), (4,14), row 5 except the thumbs and the pad positions, row 6
  except the DIP switches and the pad positions.

### DIP switches

`SW2`, six positions: switch `n` at (6, n − 1), closed = ON `(likely: dmk notes; US saw (6,4) closed with switch 5
on)`. They are switches, not keys: they never produce key events. Meanings follow ikarosu's conventions
`(decided 2026-12-11)`:

| Switch | Position | When read | ON means |
|---|---|---|---|
| SW1 | (6,0) | at every request that needs the presence chord | the chord is granted at once ([vial.md](vial.md#presence-chord)): a bench switch for a keyboard whose chord cannot be held |
| SW2 | (6,1) | once, at start-up | diagnostics: the keyboard firmware adds the diagnostic serial console ([console.md](console.md)) as a second USB function; OFF = no console |
| SW3–SW5 | (6,2)–(6,4) | — | nothing (reserved) |
| SW6 | (6,5) | once, at start-up | recovery: enter PFU's updater instead of starting ([failsafe.md](failsafe.md)); the way back when keys and the host do not work. Never ST's ROM DFU |

Start-up reads (SW2, SW6) take two samples at least 20 ms apart, as the Esc check does, and need both to agree.
Changing SW2 or SW6 therefore takes a power cycle; SW1 works at once. The diagnostic image (milestone 1) honours
SW6 only; it is a console already.

### Virtual positions

(5,11), (5,12), (6,11), (6,12), (7,3), (7,4), (7,11), (7,12): gesture-pad actions, two per pad
([vial.md](vial.md)). (7,7): the pointing stick's tap ([stick.md](stick.md#the-sticks-own-buttons)), set by the
stick driver alone `(decided 2026-12-11, user)`. Scan results at these positions are ignored, so a stray contact on row 5 or 6 cannot fake a
pad action. The pad driver alone sets them.

## Scanning

- Idle: every row and column is an input with internal pull-up.
- For each row 0–6 in turn: drive that row open-drain low, wait at least 50 µs, read all 15 columns (low =
  closed), release the row back to input with pull-up. Never drive a row or column high push-pull.
- A full pass of 7 rows MUST complete at least every 1 ms.
- Only one row is driven at a time. Diodes on every switch `(stock: the scan relies on them)` mean any number of
  keys can be held without ghosting: full n-key rollover.

### How stock does it `(stock)`

Read from the JIS B2.09 image; the US B0.09 image does the same.

- **Before the matrix starts**, stock's board defaults leave the six `PB` row pins analog. Its matrix start-up then
  makes every row (including the declared row 7) and every column an input with internal pull-up, before the
  first scan. Stock's board start-up (below and in [pins.md](pins.md#what-stock-sets-up-before-the-first-scan))
  runs before the matrix start-up.
- **Outside its scan slot a row is an input with internal pull-up**: never an output, never push-pull, never
  open-drain high. This is the same idle state as ours; rows and columns are idled identically.
- **In its slot** the row becomes an open-drain output (no internal pull, lowest speed) and its output latch is
  cleared, so it goes low. Stock waits only a few dozen CPU cycles (well under 1 µs) before reading the columns,
  then returns the row to input with pull-up, then gives up the CPU for one OS tick (about 100 µs nominal) before
  the next row, whether or not a key is down. Our 50 µs settle is deliberately longer `(decided)`.
- **Columns** stay inputs with pull-up all the time; stock never drives a column.
- **Only one row is special-cased anywhere in stock: row 2 (`PB13`).** Just before stock powers the MCU down to
  standby or shutdown, it switches `PB13` alone to input with internal **pull-down**; for the power-down state
  itself it gives rows 0–3 (`PB15`–`PB12`, `PB13` included) pull-ups and rows 4–5 (`PB11`, `PB10`) pull-downs in
  the power controller. Stock otherwise never reads, drives or reconfigures `PB13` except as row 2. Why it treats
  `PB13` differently is `(open)`; it fits a line that has something else on it (next section).

## Row 2 (`PB13`) held low

Observed: `PB13` reads 0 between scans while it is an input with internal pull-up and nothing is pressed; every
other row reads 1 `(JIS, hardware log 2026-12-11)`. The reference project's pin survey on the US board, run under
its prober image, read `PB13` **0 under both pull-up and pull-down**, the only row to do so; the other rows
followed the pull `(US)`. So it is the board design, not our unit.

Effect on a `COL2ROW` scan: a closed row-2 switch ties its column, through the diode, to the low row line, so the
column reads closed during **every** row's slot. Each home-row key brings its whole column (hardware log). Keys in
other rows are unaffected.

What this says about the line:

- Whatever holds `PB13` low beats the ~40 kΩ internal pull-up to below the input low threshold (≈ 0.3 × VDD):
  either a resistance to ground of roughly 15 kΩ or less, or a chip output (or the protection diodes of an
  unpowered chip) holding it `(likely: arithmetic)`. Reading 0 under pull-down too cannot tell these apart.
- **Stock scans `PB13` exactly as we do** (above), yet the user's typing check after the stock reinstall passed
  (hardware log); with this fault every home-row key would type a whole column, hard to miss. So under stock
  `PB13` idles high, and what holds it low is something **stock switches off at
  start-up, before its first scan**, that our images do not do `(likely: inference from the two facts)`. The
  start-up differences are listed in [pins.md](pins.md#what-stock-sets-up-before-the-first-scan); which one frees
  `PB13` is `(open)`.
- Neither the stock firmware nor the reference project names anything else on `PB13`: no pull-down resistor, no
  nRF52 pin, no alternate function in use. What is physically on the line is `(open)`; only a meter or a pin
  test can settle it.

Rules meanwhile:

- Keep the idle state above (input with pull-up). **Never drive `PB13` high** to fight the holder: if a chip output
  holds it, push-pull high would short two outputs.
- Changing any other pin to free `PB13` is a hardware experiment: one candidate per build, the user's OK first
  ([pins.md](pins.md#test-vectors), vector 4).
- If no stock start-up step frees `PB13`, a decoding workaround is possible but needs the user's decision
  `(proposed, not decided)`: add an eighth slot per pass with **no** row driven; a column low in that slot can only
  be held by row 2, so it gives row 2's keys directly, and those columns are ignored in the other rows' slots. Cost:
  a key in another row of the same column as a held row-2 key is not seen while the row-2 key is down.

## Debounce `(decided)`

Per position: a change is accepted when the position has read the new state on every scan for 5 ms in a row
(symmetric, deferred). Press-to-report latency is therefore 5–6 ms; a contact bouncing for less than 5 ms produces
nothing. The DIP switches use the same rule.

## Edge cases

- A key held at start-up is reported as pressed once debounced; it is not dropped. (Only Esc at reset has a
  special meaning, in [failsafe.md](failsafe.md).)
- A phantom position that turns out to have a switch simply works; one that never closes costs nothing.
- Everything held at once (72 switches): every position reports pressed; nothing is lost.
- The matrix does not stop while USB is suspended or unplugged (no power saving, [platform.md](platform.md)).

## Test vectors

1. **Host, debounce:** samples every 1 ms for one position: `0 0 1 0 1 1 1 1 1 1 1 1` → press accepted at the 5th
   consecutive `1` (sample 8, counting from 0); `1 1 0 1 1 1` while pressed → no release.
2. **Host, virtual positions:** a scan reading (6,11) closed produces no event.
3. **Hardware, unverified, needs the user's OK** (reference prober `AT+MATRIX`, or our console once it has a matrix
   watch): press every key, the three thumb buttons, and flip each DIP switch; each reports the position in the
   table above. Decide (0,13) versus (0,14) for BS, and confirm ¥ and Enter.
4. **Hardware, row 2 `(JIS)`:** the whole inference above rests on stock typing the home row cleanly; if in
   doubt, confirm it on stock first (a stock reinstall, the user's OK). Then: idle, nothing pressed, `AT+GPIO` shows bit 13 of GPIOB `idr` set once `PB13` is
   freed (today it reads clear). Then A alone reports (2,1) only, and J alone (2,7) only.
