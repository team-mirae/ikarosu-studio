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
| `PA0` | battery voltage, ADC1 input 5, through a divider enabled by `PD2` | analog input | `(stock)` | untouched |
| `PA1` | pointing-stick power enable, active low | open-drain; external pull-up (US survey: high under both pulls) | `(stock; US survey)` | untouched (stick off) |
| `PA2` | `USART2` TX to the Bluetooth nRF52, 115200 8N1, AF7 | output | `(stock; US observed)` | untouched |
| `PA3` | `USART2` RX from the nRF52 | input | `(stock; US observed)` | untouched |
| `PA4`–`PA7` | status LED select, LED 1–4 left to right, active low | open-drain only, never push-pull | `(stock; US observed)` | untouched |
| `PA8`, `PA9`, `PA10` | status LED colour R, G, B, active low (stock: `TIM1` CH1–3 PWM, AF1) | open-drain only, never push-pull | `(stock; US observed)` | untouched |
| `PA11`, `PA12` | USB D−, D+ | USB | `(JIS)` | USB |
| `PA13` | SWDIO; stock drives it low at boot, role unknown | — | `(stock)` role `(open)` | untouched (never reconfigure) |
| `PA14` | SWCLK; also the LED supply gate, high = LEDs powered | push-pull when used as the gate | `(stock; US observed)` | untouched (LEDs stay dark) |
| `PA15` | matrix row 6 | open-drain low when scanned | `(stock)` | untouched |
| `PB0` | Side Right pad (`0x0B`) interrupt, active low, released by any transfer to that pad | input, no pull (pad drives open-drain; external pull-up) | `(US observed)` | untouched |
| `PB1` | Front Right pad (`0x0A`) interrupt | as `PB0` | `(US observed)` | untouched |
| `PB2` | Side Left pad (`0x08`) interrupt | as `PB0` | `(US observed)` | untouched |
| `PB3` | Front Left pad (`0x09`) interrupt | as `PB0` | `(US observed)` | untouched |
| `PB4` | pointing-stick PS/2 data | open-drain | `(stock)` | untouched |
| `PB5` | pointing-stick PS/2 clock (stock: falling-edge interrupt) | open-drain | `(stock)` | untouched |
| `PB6` | control line to the nRF52 (stock: low early in boot, released at the end of its init) | open-drain | `(stock)` role `(likely)` | untouched |
| `PB7` | EEPROM write protect (stock drives it low around writes) | output | `(stock)` polarity `(open)` | untouched |
| `PB8` | I²C SCL | open-drain, external pull-up | `(JIS)` | bus commands only ([i2c.md](i2c.md)) |
| `PB9` | I²C SDA | open-drain, external pull-up | `(JIS)` | bus commands only |
| `PB10`–`PB15` | matrix rows 5, 4, 3, 2, 1, 0 (`PB15` = row 0) | open-drain low when scanned | `(stock)` | `PB15` only, in the Esc check |
| `PC0`–`PC4`, `PC6`–`PC15` | matrix columns (order below) | input with pull-up when scanned | `(stock)` | `PC15` only, in the Esc check |
| `PC5` | USB VBUS sense (stock also uses it as a standby wake pin) | input | `(stock)` | untouched |
| `PD2` | battery divider enable, active low | open-drain | `(stock)` | untouched |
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
   `PA0` read low/low, `PA1` and `PA3` high/high, `PA2` and `PA4`–`PA10` followed the pull, `PA15` high/high `(US)`.
