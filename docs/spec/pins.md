# Pins

## Purpose

Every STM32 pin we know on the HHKB Studio JIS, its role, how sure we are, and what an image may do with it. The
LQFP64 package bonds out `PA0`–`PA15`, `PB0`–`PB15`, `PC0`–`PC15`, `PD2`, `PH0`, `PH1` and `PH3` (BOOT0). Every one
of them has a known or suspected role; there are no spare pins.

Most roles come from stock firmware written for the US board `(stock)`; the JIS B2.09 image uses the same GPIO
tables `(likely, per the dmk notes)`. Only the I²C bus and USB are confirmed on our unit `(JIS)`.

## Policy

- **Reset state is the default.** A pin no spec claims stays as the reset left it (analog, no pull; the SWD pins in
  their debug function). Milestone 1 claims only USB, the I²C pair during console commands, and two matrix pins
  during the Esc check.
- **Never drive a line high that another chip or a pull-up owns.** Inputs with internal pulls and open-drain
  outputs held low are always safe on a shared or unknown line; push-pull is allowed only where a spec says so.
- **Driving any pin from the console** (beyond the commands in [console.md](console.md)) needs the user's OK
  (CLAUDE.md, hardware rules).
- Changing a pin's mode: set its output level first, then type, speed, pull and alternate function, and the mode
  last, all with interrupts masked, so it never passes through push-pull high on the way.

## Table

| Pin | Role | Direction / electrical | Confidence | Milestone 1 |
|---|---|---|---|---|
| `PA0` | battery voltage, ADC1 input 5 (10-bit), through a divider enabled by `PD2`; `V = m × 1.81 × 3.831 / 1024` ([power.md](power.md#battery-measurement)) | analog input | `(stock)` | untouched |
| `PA1` | pointing-stick power enable, active low | open-drain; external pull-up (US survey: high under both pulls) | `(stock; US survey)` | untouched (stick off) |
| `PA2` | `USART2` TX to the Bluetooth nRF52, 115200 8N1, AF7; frames `FD len type …` ([bluetooth.md](bluetooth.md)); pull-up in stock's Shutdown | output | `(stock; US observed)` | untouched |
| `PA3` | `USART2` RX from the nRF52, frames `FA len type …`; pull-up in stock's Shutdown | input | `(stock; US observed)` | untouched |
| `PA4`–`PA7` | status LED select, LED 1–4 left to right, active low | open-drain only, never push-pull | `(stock; US observed)` | untouched |
| `PA8`, `PA9`, `PA10` | status LED colour R, G, B, active low (stock: `TIM1` CH1–3 PWM, AF1) | open-drain only, never push-pull | `(stock; US observed)` | untouched |
| `PA11`, `PA12` | USB D−, D+ | USB | `(JIS)` | USB |
| `PA13` | SWDIO; stock drives it push-pull low from early start-up on and gives it a pull-up only in Shutdown ([power.md](power.md#stocks-off-and-the-power-button)); driving it low frees `PB13` `(JIS, 2026-12-11)`; maybe a supply enable | — | `(stock; JIS)` role `(open)` | untouched (never reconfigure) |
| `PA14` | SWCLK; also the LED supply gate, high = LEDs powered | push-pull when used as the gate | `(stock; US observed)` | untouched (LEDs stay dark) |
| `PA15` | matrix row 6 | open-drain low when scanned | `(stock)` | untouched |
| `PB0` | Side Right pad (`0x0B`) interrupt, active low, released by any transfer to that pad | input, no pull (pad drives open-drain; external pull-up) | `(US observed)` | untouched |
| `PB1` | Front Right pad (`0x0A`) interrupt | as `PB0` | `(US observed)` | untouched |
| `PB2` | Side Left pad (`0x08`) interrupt | as `PB0` | `(US observed)` | untouched |
| `PB3` | Front Left pad (`0x09`) interrupt | as `PB0` | `(US observed)` | untouched |
| `PB4` | pointing-stick PS/2 data | open-drain | `(stock)` | untouched |
| `PB5` | pointing-stick PS/2 clock (stock: falling-edge interrupt) | open-drain | `(stock)` | untouched |
| `PB6` | nRF52 wake line, active low: wakes an nRF52 in System OFF; low during stock's start-up and during factory test, released otherwise ([below](#pb6-and-the-nrf52), [bluetooth.md](bluetooth.md#pb6)) | open-drain, no internal pull; never read | `(stock)` role `(likely)` | untouched |
| `PB7` | EEPROM write protect (stock drives it low around writes) | output | `(stock)` polarity `(open)` | untouched |
| `PB8` | I²C SCL | open-drain, external pull-up | `(JIS)` | bus commands only ([i2c.md](i2c.md)) |
| `PB9` | I²C SDA | open-drain, external pull-up | `(JIS)` | bus commands only |
| `PB10`–`PB15` | matrix rows 5, 4, 3, 2, 1, 0 (`PB15` = row 0); `PB13` (row 2) is held low by something on the board ([matrix.md](matrix.md#row-2-pb13-held-low)) | open-drain low when scanned, input with pull-up otherwise | `(stock)`; `PB13` low `(JIS, US)` | `PB15` only, in the Esc check |
| `PC0`–`PC4`, `PC6`–`PC15` | matrix columns (order below); `PC13` (column 14) is also stock's Shutdown wake-up pin 2, falling edge; not the power switch, which is a hardware switch ([power.md](power.md#stocks-off-and-the-power-button)) | input with pull-up when scanned | `(stock)` | `PC15` only, in the Esc check |
| `PC5` | USB VBUS sense, **high = VBUS present**; stock's Shutdown wake-up pin 5, rising edge ([power.md](power.md#vbus-sense-pc5)) | digital input, no pull | `(stock)` | untouched |
| `PD2` | battery divider enable, active low: low 10 ms before and during the ten samples, released otherwise | open-drain | `(stock)` | untouched |
| `PH0`, `PH1` | crystal `Y1` (12 MHz on US `(US)`; unverified on JIS) | oscillator | `(US)` | untouched |
| `PH3` | BOOT0; low in use, held high by SW1 while pressed | input | `(US)` | untouched |
| NRST | reset; SW1 under the space bar pulls it | — | `(US)` | — |

## Key matrix

Logical 8 rows × 15 columns `(stock)`. Diodes point column → row (`COL2ROW`): scan by driving one row open-drain
low, reading columns under internal pull-ups, low = closed `(stock)`.

| Row | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 |
|---|---|---|---|---|---|---|---|---|
| Pin | `PB15` | `PB14` | `PB13` | `PB12` | `PB11` | `PB10` | `PA15` | none (virtual) |

| Column | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 | 12 | 13 | 14 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Pin | `PC15` | `PC14` | `PC2` | `PC12` | `PC11` | `PC10` | `PC9` | `PC8` | `PC7` | `PC6` | `PC0` | `PC4` | `PC3` | `PC1` | `PC13` |

- Stock declares row 7 on a pin this package lacks; it holds gesture-pad actions only `(stock)`.
- JIS: physical keys in rows 0–4, the three buttons under the space bar at (5, 4), (5, 5), (5, 6) `(JIS: EEPROM
  keymap; physical wiring unverified)`. See [eeprom.md](eeprom.md) for the stock JIS keymap.
- Row 6 columns 0–5 are the six DIP switches `SW2`, closed = on `(likely: dmk notes; US saw (6, 4) closed with
  switch 5 on)`. Positions (6, 11) and (6, 12) carry gesture-pad actions in the keymap.
- Esc is at (0, 0): row `PB15`, column `PC15` `(JIS: EEPROM keymap)`.

## What stock sets up before the first scan

`(stock)`, JIS B2.09 (the US B0.09 image matches). Stock's board start-up runs before its matrix start-up, in this
order:

1. `PA1` open-drain, released (pointing stick unpowered).
2. `PB6` open-drain, then low ([below](#pb6-and-the-nrf52)).
3. `PA14` push-pull high (LED supply on); it stays high while stock runs.
4. CPU clock setting.
5. `PA2`, `PA3` to `USART2` (alternate function 7); once the UART runs, `PA2` (TX to the nRF52) idles high.
6. `PA13` push-pull low; it stays low while stock runs.
7. `PD2` open-drain, released.
8. `PC5` input, no pull.
9. Starts its nRF52 link receiver and other tasks; with no VBUS on `PC5` (battery), measures the battery first
   (about 10 ms wait plus ten ADC samples) and may power down if it is too low.
10. `PB6` released.

Then the matrix start-up (all rows and columns to input with pull-up) and, later in start-up, the pointing stick
powered (`PA1` low). Before all this, stock's board defaults hold `PB3` push-pull low and `PB0` under pull-up for
about 2 s (gesture-pad lines; then inputs, no pull).

Stock types cleanly with `PB13` scanned exactly as we scan it, so one of these steps (or a combination) frees
`PB13` `(likely)`. Where stock and our images differ at the first scan:

| Pin | Stock | Our images today | Why it is a candidate |
|---|---|---|---|
| `PA13` | push-pull low | SWDIO, internal pull-up: high | Only stock output with no known role; set before the first scan and never changed; stock's power-down code handles it right next to the one `PB13` special case ([matrix.md](matrix.md#how-stock-does-it-stock)) |
| `PA2` | `USART2` TX, idle high | analog, no pull (US survey: no external pull) | nRF52 UART input floats under our images; an nRF52 pin on `PB13` would be on the other side of this link |
| `PB6` | low pulse, then released | analog (high-impedance), no pulse | the nRF52 may wait for this pulse |
| `PA14` | push-pull high | SWCLK pull-down: low; high only while the ANSI LED pattern runs | LED supply; an unpowered LED or driver stage could clamp a line |
| `PA1` | low (stick powered) | released, external pull-up: stick unpowered | an unpowered stick module could clamp a line through its protection diodes |
| `PD2` | released | analog | battery divider; unlikely |

Suggested test order (each a separate build with the user's OK; [vector 4](#test-vectors)): `PA13` low; then
`PA2` idle high with `PB6` given stock's pulse; then `PA14` high; then `PA1` low. Stop at the first that frees
`PB13`. A cheaper first look needing no new pin rule: read `AT+GPIO` while the ANSI LED pattern runs (`PA14`
high).

## `PB6` and the nRF52

`(stock)` unless tagged. Stock uses `PB6` only as an output, never reads it, and never enables an internal pull
on it.

- **Before start-up:** stock's board defaults put `1` in `PB6`'s output latch and leave the pin analog
  (high-impedance).
- **Start-up, step 2 above:** `PB6` becomes an open-drain output (lowest speed, no pull). With the latch at `1`
  this is still released; the latch is then cleared, so `PB6` goes **low**. This happens early: after the `PA1`
  setup, before the LED supply, the clock change, the UART pins, USB and the matrix.
- **Release, step 10:** the latch is set again; open-drain, so the STM32 lets go and the line goes to whatever the
  nRF52 side or the board holds it at. The STM32 never drives `PB6` high. The US survey saw `PB6` follow the
  STM32's own pull both ways, so there is no strong pull on the board side, at least while the prober ran `(US)`.
- **Pulse length:** stock waits for nothing in between; on USB power the low lasts only as long as steps 3–9
  take, well under a millisecond `(likely, not timed)`. On battery it includes the battery measurement, about
  10 ms or more `(likely)`.
- **While running:** released. Sleep, USB suspend, power-down and the reboot into the updater (`0B 02`) do not
  touch it.
- **Factory test (DUT) commands** from the host on the vendor interface (usage page `0xFF60`), report bytes
  `03 11 08 06 xx` (also accepted from the nRF52 link's raw-report frames):
  - `xx = 00`, "Enter DUT": `PB6` driven low, then a command frame to the nRF52 over `USART2`.
  - `xx = 02`, "Exit DUT": a command frame to the nRF52, then `PB6` released for 1000 ms nominal, then driven low
    again, and it stays low until the next reset.
  - `xx = 01`: a command frame only; `PB6` untouched.
- **Role `(likely)`: the nRF52's wake line.** Before stock shuts the STM32 down it sends the nRF52 into System OFF,
  where the nRF52 wakes only when one of its pins (input, pull-up, "sense low") is pulled low `(stock: nRF52
  side)`; `PB6` is the only STM32 output that goes low at every start. It is not a plain reset: stock talks to the
  nRF52 over the UART while holding it low ("Enter DUT").
- **Our images:** the keyboard firmware gives the start-up pulse (10 ms low, then released) and never drives `PB6`
  otherwise ([bluetooth.md](bluetooth.md#pb6)); the diagnostic image leaves it in its reset state. Never enter or
  exit DUT.

## Edge cases

- A pin in analog mode reads 0 whatever its level. Read pins as inputs.
- `PA14` as the LED gate makes SWD unusable while it is driven; irrelevant under RDP 1. The keyboard firmware drives
  it push-pull high only while an LED pattern runs (ANSI mode, [controls.md](controls.md)) and returns it to its
  reset state (SWCLK, pull-down) afterwards; LED select and colour lines stay open-drain `(decided 2026-12-11,
  user; LED wiring unverified on JIS)`.
- The pad interrupt lines and `PA1`, `PA3`, `PB*` pull-ups were surveyed on the US unit only; a JIS survey (inputs
  under pull-up then pull-down) would confirm them and needs the user's OK.

## Test vectors

1. `(JIS)` With the image running, an I²C scan on `PB9`/`PB8` finds `0x08`–`0x0B`, `0x54`, `0x5C`
   ([i2c.md](i2c.md)), confirming the bus pins and their pull-ups.
2. **Unverified:** holding Esc while plugging in reads (0, 0) closed on two samples 20 ms apart and enters the
   updater ([failsafe.md](failsafe.md)).
3. **Unverified, for a later survey command:** on the US unit, with every free pin under pull-up then pull-down,
   `PA0` read low/low, `PA1` and `PA3` high/high, `PA2` and `PA4`–`PA10` followed the pull, `PA15` high/high `(US)`;
   rows `PB10`–`PB12`, `PB14`, `PB15` and `PB6`, `PB7` followed the pull; **`PB13` read low/low**; columns
   `PC0`–`PC13` and `PC5` high/high.
4. **Hardware, needs the user's OK per build:** with one candidate from [the table above](#what-stock-sets-up-before-the-first-scan)
   set as stock sets it, from start-up and before the first scan, `AT+GPIO` idle reads GPIOB `idr` bit 13 set.
   Today (`0.1.0+gc88d2e2`, none of them set) it reads clear `(JIS)`.
