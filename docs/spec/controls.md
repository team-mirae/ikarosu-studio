# Hardware controls

## Purpose

The keyboard's own settings that keys change at run time: output selection, Bluetooth pairing, battery display,
gesture pads on and off, pointing-stick sensitivity and pointer acceleration. Each control is a custom keycode
([vial.md](vial.md)); the console offers the same controls for testing. The devices themselves (pad driver, stick
driver, Bluetooth link, LEDs) have their own specs; this file fixes what the controls do to them.

## Custom keycodes

Vial's keyboard range, `0x7E00` + index, in the order of `customKeycodes` in [vial.json](vial.json). The index is
part of the stored keymap, so it MUST NOT change once released; new controls go at the end.

| Index | Code | Name | Action |
|---|---|---|---|
| 0 | `7E00` | Output USB | send keys over USB |
| 1–4 | `7E01`–`7E04` | BT 1–4 | send keys over Bluetooth profile 1–4 |
| 5–8 | `7E05`–`7E08` | Pair 1–4 | pair Bluetooth profile 1–4 |
| 9 | `7E09` | Battery | show the battery level on the status LEDs |
| 10–12 | `7E0A`–`7E0C` | Pads on / off / toggle | all four gesture pads |
| 13–15 | `7E0D`–`7E0F` | SL pad on / off / toggle | Side Left |
| 16–18 | `7E10`–`7E12` | FL pad on / off / toggle | Front Left |
| 19–21 | `7E13`–`7E15` | FR pad on / off / toggle | Front Right |
| 22–24 | `7E16`–`7E18` | SR pad on / off / toggle | Side Right |
| 25 | `7E19` | Stick faster | sensitivity one level up |
| 26 | `7E1A` | Stick slower | sensitivity one level down |
| 27–36 | `7E1B`–`7E24` | Stick 1–10 | sensitivity level 1–10 |
| 37–39 | `7E25`–`7E27` | Accel on / off / toggle | pointer acceleration |
| 40 | `7E28` | Pair | pair the current Bluetooth profile: the one selected last, profile 1 if none yet |
| 41–44 | `7E29`–`7E2C` | Profile 1–4 | select keymap profile 1–4 ([keymap.md](keymap.md)); also leaves ANSI mode |
| 45 | `7E2D` | ANSI mode | ANSI compatibility mode on/off (below) |
| 46–48 | `7E2E`–`7E30` | Natural scroll on / off / toggle | natural scrolling, current profile |
| 49–51 | `7E31`–`7E33` | Natural pointing on / off / toggle | natural pointing, current profile |

Every control acts on key **press** and does nothing on release or auto-repeat. An unknown custom code does nothing.

## Output and Bluetooth (0–9, 40)

Default keys, as on the HHKB Hybrid and ikarosu: Fn+Ctrl+1–4 (BT 1–4), Fn+Ctrl+0 (USB), Fn+Ctrl+Q (Pair)
([keymap.md](keymap.md)). Explicit only `(decided)`: the output changes on these keys and on nothing else. Unplugging USB does not fall back
to Bluetooth; plugging it in does not switch to USB. Selecting an output releases every key held on the old one
first. Pairing, profile storage and the battery display are specified with the Bluetooth link and LEDs; until those
specs exist these keys do nothing.

## Gesture pads (10–24)

- Each pad has an enabled flag. Default: all four enabled.
- **On / off / toggle** set, clear or invert the flag of that pad; the "all pads" keys apply the same to all four
  (toggle inverts each pad's own flag).
- **Off means ignored, not powered down:** the firmware drops the pad's gestures and no longer presses its virtual
  keys ([matrix.md](matrix.md#virtual-positions)). It sends nothing to the pad, so no pad register changes and the
  bus rules of [i2c.md](i2c.md) stay as they are. A virtual key held by that pad at the moment it is turned off is
  released at once.
- Turning a pad on takes effect with its next gesture.

## Pointing-stick sensitivity (25–36)

- Ten levels, 1–10; default 5.
- Level `L` multiplies the stick's output speed by `m(L) = 2^((L − 5) / 2)`:

| Level | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 |
|---|---|---|---|---|---|---|---|---|---|---|
| Multiplier | 0.25 | 0.354 | 0.5 | 0.707 | 1 | 1.414 | 2 | 2.828 | 4 | 5.657 |

- **Faster / slower** move one level and stop at 10 and 1 (no wrap). **Stick N** sets level N.
- The multiplier applies with acceleration on and off.

## Pointer acceleration (37–39)

On by default. Shape `(decided 2026-12-11, user)`: **very slow for light pushes, then a rapid rise, then a plateau**
at top speed. (Replaces the first model, taken from mousemaster.)

The stick driver turns each stick report into a **deflection** `r` (0–1): the report's movement magnitude divided by
the full-scale value, capped at 1. Direction is the report's direction. The firmware then produces cursor speed
`v(r)` in counts per second and emits counts at 1 kHz (or every USB/Bluetooth report interval), carrying the
fractional remainder from tick to tick so slow motion is never lost.

- **Acceleration on:** with `t` = dead zone, `x = (r − t) / (1 − t)`:
  - `r ≤ t`: `v = 0`, and the remainder is cleared.
  - `S = smoothstep((r − (knee − width / 2)) / width)`, where `smoothstep(k) = 3k² − 2k³` for `k` clamped to 0–1.
  - `v = m(L) × M × (fine × x^exp × (1 − S) + S)`.
  - Below the rise, speed is a small fraction (`fine`) of `M` that grows gently with the push. Across
    `knee ± width / 2` it climbs smoothly to `M` and stays there. The curve is continuous and never decreases.
- **Acceleration off** `(decided 2026-12-11, user)`: the first build's curve, fixed (not tunable): mousemaster's,
  with full scale 45, `M` = 1,200, dead zone 0.06, `fine = 0.25 × x^2.2`, saturation 0.75 and boost
  `(1 − fine(0.75)) × k^5`, `k = min(1, (r − 0.06) / 0.69)`; scroll = 0.02 × the pointer speed.

| Parameter | Saved value (user, 2026-12-11) | Console name |
|---|---|---|
| full scale | 80 counts per report (the JIS unit's hard pushes reach 84–113; stick.md) | `FS` |
| top speed `M` | 1,680 counts/s at level 5 | `M` |
| dead zone `t` | 0.06 | `DZ` (per mille) |
| slow-region scale `fine` | 0.10 of `M` | `FINE` (per mille) |
| slow-region exponent `exp` | 1.3 | `EXP` (×1000) |
| centre of the rise `knee` | 0.70 | `KNEE` (per mille) |
| width of the rise | 0.36 (rise from 0.52 to 0.88) | `WIDTH` (per mille) |

All of them are tuned live on hardware with `AT+STICKTUNE` (RAM only); chosen values become the built-in defaults.

## Scroll layer

While layer 2 is active (by default: the middle thumb button held, `MO(2)`), the stick scrolls instead of moving
the pointer `(decided)`:

- Same deflection, sensitivity level and remainder carrying as the pointer, emitted as wheel (vertical) and
  horizontal-wheel counts. With acceleration on, the Scroll layer has **its own curve of the same shape**
  `(decided 2026-12-11, user)`, in notches/s: dead zone 0.06 (`SDZ`), `fine` 0.25 (`SFINE`), `exp` 1.0 (`SEXP`),
  `knee` 0.60 (`SKNEE`), width 0.50 (`SWIDTH`), plateau 24 notches/s (`SM`): about 1, 3, 13 and 24 notches/s at
  `m` = 20, 32, 48 and 64. With acceleration off: 0.02 × the pointer speed (the first build).
- Push away from you = scroll up (positive wheel); push right = scroll right. The host's natural-scrolling setting
  applies on top.
- Entering or leaving the layer clears the remainder, so no stray step carries over. Pointer motion and scrolling
  are never sent together.
- Keys still type while it is active (the layer is transparent).

## Natural scrolling and natural pointing (46–51) `(decided 2026-12-11, user)`

Two options per profile. **Natural scrolling** reverses the stick's scroll direction (both axes) from the Scroll
layer's rule above; **natural pointing** reverses the pointer's direction (both axes). Defaults: OFF in profiles 1,
3 and 4, ON in profile 2. The keys act on the current profile. No default key positions; they are for remapping.
Until the stick driver exists they change only the setting.

## ANSI compatibility mode (45) `(decided 2026-12-11, user)`

For a host set to the US (ANSI) layout: every key types what its JIS keycap says. Adopted from team-mirae/ikarosu
`docs/ansi-mode.md` (its table and its Shift rules), with these differences:

- **Enter and leave:** the `ANSI mode` key, Fn2 + right Shift by default, turns it on and off. Any `Profile N` key
  also leaves it, and so do plain right Shift and the language keys (半角/全角, 英数, かな, 無変換, 変換, カタカナ),
  recognised by the keycode they resolve to; such a key then does its normal job (right Shift shifts, 英数 sends
  英数) `(decided 2026-12-11, user)`. Esc, Fn, Ctrl and left Shift do not leave it.
- **Shift:** either Shift held selects the shifted column.
- **Bada-tide refuses** while it is on ([tide.md](tide.md)).
- **LED** `(decided 2026-12-11, user)`: while it is on, the status LEDs show yellow (red + green) running backwards:
  LED 4, 3, 2, 1 for 125 ms each, then 500 ms dark, repeating every second. All LEDs dark when it ends.

Translation by the keycode the press resolves to (so it follows remaps); Shift-dependent keys are decided at press:

| JIS key (usage) | Alone sends (US) | With Shift sends (US) |
|---|---|---|
| 2 (`1F`) | 2 | Shift+' (") |
| 6 (`23`) | 6 | Shift+7 (&) |
| 7 (`24`) | 7 | ' with Shift lifted |
| 8 (`25`) | 8 | Shift+9 (() |
| 9 (`26`) | 9 | Shift+0 ()) |
| 0 (`27`) | 0 | nothing |
| - (`2D`) | - | = with Shift lifted |
| ^ (`2E`) | Shift+6 (^) | Shift+` (~) |
| ¥ (`89`) | \ (`31`) | Shift+\ (\|) |
| @ (`2F`) | Shift+2 (@) | ` with Shift lifted |
| [ (`30`) | [ (`2F`) | Shift+[ ({) |
| ; (`33`) | ; | Shift+= (+) |
| : (`34`) | Shift+; (:) | Shift+8 (*) |
| ] (`32`) | ] (`30`) | Shift+] (}) |
| ろ (`87`) | \ (`31`) | Shift+- (_) |

A Shift the firmware adds or lifts reaches the host in a report of its own, before the key on press and after it on
release (macOS reads an NKRO report in usage order). This also holds for any keycode with modifiers
(`0x0100`–`0x1FFF`).

## Persistence

The pad flags, the sensitivity level, the acceleration flag and each profile's natural scrolling and natural
pointing flags `(decided 2026-12-11, user)` survive power cycles, in the settings record at EEPROM `0x3C00`
([keymap.md](keymap.md#storage)). A changed setting is saved no sooner than 2 s after the last change, so stepping
through levels costs one write.

## Console (testing)

`AT+PAD=<pad>,<ON|OFF|TOGGLE>` (`pad` = `ALL`, `SL`, `FL`, `FR`, `SR`), `AT+STICK=<1..10|UP|DOWN>`,
`AT+ACCEL=<ON|OFF|TOGGLE>`, `AT+STICKTUNE[=<name>,<value>|=DEFAULT]` (the curve parameters above, RAM only), and
`AT+CONTROLS` → `+CONTROLS: pads=<SL><FL><FR><SR as 0/1> stick=<L> accel=<0|1>
profile=<1-4> ansi=<0|1> natural_scroll=<0|1> natural_pointing=<0|1>` (the last two for the current profile).
Each acts exactly like the key.

## Test vectors

1. Defaults: `+CONTROLS: pads=1111 stick=5 accel=1 profile=1 ansi=0 natural_scroll=0 natural_pointing=0`.
   After `Profile 2`: `profile=2 ... natural_scroll=1 natural_pointing=1`.
2. `Stick slower` × 6 from level 5 → level 1 (stops); `Stick faster` × 12 → level 10.
3. From `1111`: `FL pad toggle` → `1011`; `Pads toggle` → `0100`; `Pads on` → `1111`.
4. Acceleration on, level 5, saved values: `v` = 0 at `m` ≤ 4.8; below 3 counts/s at `m` = 6; 10–35 at `m` = 20;
   200–400 at `m` = 48; 1,680 from about `m` = 70. Level 7 doubles each value; level 1 quarters it.
5. Acceleration off (first build's curve): `v`(`m` = 20) ≈ 98.2, `v`(23) ≈ 184.8, `v`(30) ≈ 665.1, 1,200 from `m` ≈ 34;
   0 at `m` = 2.7.
6. Remainder: at `v` = 300 counts/s and 1 kHz ticks, 1 s of motion emits exactly 300 counts.
7. ANSI mode on, no Shift: ^ → Shift+6; ¥ → `31`. With Shift held: 2 → Shift+'; 7 → ' with no Shift in the
   report; 0 → nothing. Shift+6 for ^ arrives as two reports: Shift alone, then Shift and 6.
8. Fn2 + right Shift turns ANSI mode on; again turns it off; Fn2 + 3 turns it off and selects profile 3.
9. With ANSI mode on: right Shift alone turns it off and sends right Shift; 英数 turns it off and sends 英数; left
   Shift and Esc leave it on.
10. ANSI LED: at 0, 125, 250, 375 ms into each second LED 4, 3, 2, 1 is lit; from 500 ms to the end of the second,
    none.
