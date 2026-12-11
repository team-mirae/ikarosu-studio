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
([vial.md](vial.md)). Scan results at these positions are ignored, so a stray contact on row 5 or 6 cannot fake a
pad action. The pad driver alone sets them.

## Scanning

- Idle: every row and column is an input with internal pull-up.
- For each row 0–6 in turn: drive that row open-drain low, wait at least 50 µs, read all 15 columns (low =
  closed), release the row back to input with pull-up. Never drive a row or column high push-pull.
- A full pass of 7 rows MUST complete at least every 1 ms.
- Only one row is driven at a time. Diodes on every switch `(stock: the scan relies on them)` mean any number of
  keys can be held without ghosting: full n-key rollover.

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
