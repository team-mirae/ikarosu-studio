# Battery and power

## Purpose

How the keyboard firmware knows whether USB power is present, measures the battery, shows and reports the battery
level, and what it must (and must not) do to keep running on batteries. Also what stock's "off" is and what the
power button does. The Bluetooth side of the battery level is in [bluetooth.md](bluetooth.md#battery-level).

Sources: PFU's stock JIS firmware B2.09 (STM32 and nRF52 applications), read by disassembly `(stock)`; nothing here
has been measured on our unit yet.

## Answer first: running on batteries

Stock does **nothing** to hold its own power on: no latch pin, no regulator enable, no request to the nRF52 `(stock:
no such output exists; every pin stock drives is accounted for in [pins.md](pins.md))`. With batteries fitted the
STM32 is powered and runs until it puts itself into Shutdown mode, which is stock's only "off" (below). So our
images, which never enter a low-power mode, stay powered on batteries as they are `(likely)`.

What the user saw on battery (no LEDs, nothing works) is explained without any power problem:

1. The keyboard firmware lights LEDs only for ANSI mode and the presence chord, so dark is normal.
2. It has no Bluetooth yet, so on battery keys go nowhere.
3. Its USB-configuration deadline ([failsafe.md](failsafe.md#2-usb-configuration-deadline)) counts without USB too:
   20 s after start it enters PFU's updater, which waits for a USB host for ever. Until batteries are removed or
   USB is plugged in, the keyboard then looks dead.

So, for battery use, every keyboard image MUST:

- count the USB deadline only while VBUS is present (`PC5` high, below), restarting the 20 s each time VBUS
  appears, and never once the host has configured the device ([failsafe.md](failsafe.md) is amended accordingly);
- keep `PA13` driven low from start-up (it already does). Its role is `(open)`; stock holds it low whenever it runs
  and only lets it go in Shutdown, so it may enable a supply;
- keep the LED supply gate `PA14` as [controls.md](controls.md) and [pins.md](pins.md) say (high only while a
  pattern shows);
- do nothing else for power. In particular it MUST NOT enter Sleep, Stop, Standby or Shutdown except when the user
  turns the keyboard off with the power button, if that button turns out to be firmware-controlled (below).

## VBUS sense (`PC5`)

- `PC5`: digital input, no internal pull `(stock)`. **High = USB power present, low = none** `(stock: high selects
  the "USB power" battery value 6.00 V and skips the battery measurement)`.
- Read it as a GPIO input (not analog; an analog pin reads 0). Debounce: two equal reads 10 ms apart before acting
  on a change `(decided 2026-12-11)`.
- In stock's Shutdown it is wake-up pin 5 (rising edge), so plugging in USB turns a stock-off keyboard on `(stock)`.
- VBUS changes never change the output (README, difference 1).

## Battery measurement

### Hardware `(stock)`

| Pin | Role |
|---|---|
| `PD2` | divider enable, **active low**: open-drain output; low = divider connected, released = off (no drain) |
| `PA0` | divider tap, ADC1 input 5, analog mode |

The battery is four AA cells `(likely: 6.00 V stands for USB, thresholds sit at 1.0–1.15 V per cell)`.

### Procedure

1. Only when `PC5` reads low (no VBUS). With VBUS the battery is not measured and its value is reported as 6.00 V
   `(stock)`.
2. Drive `PD2` low. Wait 10 ms `(stock)`.
3. Take 10 single conversions of ADC1 channel 5 at 10-bit resolution (0–1023), one after another. Use a long sample
   time (the divider has a high source impedance; 247.5 ADC clock cycles is the RM0394 maximum) `(decided)`; stock's
   sample time is `(open)`.
4. Release `PD2` (output bit high).
5. `t` = sum of the 10 samples − smallest − largest; `m = t >> 3` (integer, the mean of the middle eight).
6. Voltage `V = m × 1.81 × 3.831 / 1024` volts `(stock constants: 1.81 V is stock's ADC reference, 3.831 the divider
   ratio)`. Full scale (1023) is about 6.93 V. Centivolts `cV = ⌊V × 100⌋`.

Single-precision arithmetic as stock's may differ from exact arithmetic by 1 cV at band edges; tests allow ±1 cV.

- When: once at start-up (before Bluetooth starts), then every 30 s while VBUS is absent, and on demand (Battery
  control, before pairing) `(decided 2026-12-11, proposed; stock measures on events and timers)`. A measurement holds
  the main loop for about 11 ms, which the watchdog and matrix scan tolerate; or run it as a state machine.
- The ADC MUST be reset through RCC and calibrated once before first use (RM0394 procedure); its clock and regulator
  start-up waits are bounded like every other wait ([platform.md](platform.md#clocks)).

### Bands

| Band | Voltage | Stock meaning | nRF52's BLE level |
|---|---|---|---|
| full | `cV` > 460 | — | 100 % |
| mid | 441–460 | at or below 4.6 V | 15 % |
| low | 411–440 | at or below 4.4 V | 5 % |
| very low | ≤ 410 | at or below 4.10 V: stock refuses to start, refuses to pair, and powers down | 0 % |
| USB | VBUS present | — | 100 % (600 sent) |

## Battery display (control 9)

Proposed until the LED spec exists `(proposed 2026-12-11)`: a press shows the band for 3 s on the four status LEDs,
then they go dark (or back to the pattern that was running, such as ANSI mode). Full: LEDs 1–4 green; mid: 1–3
green; low: 1–2 green; very low: LED 1 red; USB power: LEDs 1–4 blue. A fresh measurement is taken first when
VBUS is absent.

## Low battery: stock and ours

- **Stock** powers itself down (Shutdown, wake only by USB) when it starts on a battery at or below 4.10 V, when
  pairing is asked for at or below 4.10 V, and after a low-battery timer `(stock)`.
- **Ours** never powers down (README, differences 2 and 3). At or below 4.10 V on battery: Pair is refused
  ([bluetooth.md](bluetooth.md#controls)) with the very-low display; everything else keeps working until the
  batteries can no longer run the board `(decided 2026-12-11, proposed)`.

## Stock's "off" and the power button

Stock has no off switch in firmware other than the STM32's **Shutdown** mode `(stock)`:

1. Tell the nRF52 to enter System OFF (`FD 03 04 00 04`; it then wakes only on its wake pin, [bluetooth.md](bluetooth.md#pb6)).
2. Stick power off (`PA1` released); gesture pads to their sleep register value.
3. Set the Shutdown pull configuration: `PC13` pull-up; `PB10`, `PB11` pull-down; `PB12`–`PB15` pull-up; `PA2`,
   `PA3`, `PA13` pull-up. Enable wake-up pin 2 (`PC13`, falling edge) unless the reason is a low battery, and
   wake-up pin 5 (`PC5`, rising edge) always.
4. Enter Shutdown. Any wake-up is a full reset: PFU's updater, then the application from scratch.

Reading of step 3 `(likely)`: `PC13` is matrix column 14 and `PB10`/`PB11` are rows 5 and 4 (pulled down), while
the other rows are pulled up. So a switch from column 14 to row 4 or 5 wakes the chip, and no key in rows 0–3 does.
The JIS keymap has no key at (4,14) or (5,14) ([matrix.md](matrix.md)): the **power button** is most likely wired
there, read as an ordinary matrix position while running. If so, it is a soft button: it can only turn the keyboard
off through firmware, and on from Shutdown.

Consequences for ours `(open: hardware check needed)`:

- If the power button closes (4,14) or (5,14): "the power button is the only off switch" (README, difference 3)
  means our firmware must implement it: held for 1 s (proposed), release all keys, send `01 06` and then
  `00 04` to the nRF52 (so it sleeps too and wakes on our `PB6` pulse), and enter Shutdown exactly as stock's step
  3 with both wake-up pins enabled. This is the one place an image may leave run mode; platform.md's rule then has
  this single exception. Pressing it again (or plugging USB) starts the keyboard.
- If it is a hardware switch on the battery line (no matrix change when pressed), nothing is needed.
- Until checked, no image enters Shutdown, and on batteries the keyboard runs until the batteries are removed.

Stock also has Stop-mode idle sleep and several idle and low-battery power-downs; we copy none of them.

## Console (testing, SW2 diagnostics)

`AT+POWER` → `+POWER: vbus=<0|1> batt_cv=<n|none> band=<full|mid|low|verylow|usb> samples_m=<m> age_ms=<n>`;
`AT+BATT` takes a fresh measurement (only without VBUS) and prints the same line. Both read only.

## Edge cases

- VBUS present and batteries fitted: VBUS wins; the battery is not measured `(stock)`.
- `PD2` released but the reading still moves with the battery: the divider is not gated as assumed; report it.
- An ADC timeout (end of conversion never set within 1 ms): the measurement is abandoned, the last value stays,
  `batt_cv=none` if there was none.
- Batteries removed while on USB: nothing changes (no measurement runs with VBUS).

## Test vectors

1. Samples `620 621 622 619 640 600 620 621 620 622` → `t` = 4,965, `m` = 620, `V` ≈ 4.198, `cV` = 419, band low.
2. Ten samples of 600 → `m` = 600, `cV` = 406, very low; 700 → 474 full; 630 → 426 low; 590 → 399 very low.
3. Band thresholds in samples (exact arithmetic; ±1 at each edge): `m` ≥ 681 full (`cV` 461+), 652–680 mid,
   607–651 low, ≤ 606 very low.
4. `PC5` high → band USB, `06 06 02 58` sent on a battery request; no `PD2` activity.
5. Failsafe: with `PC5` low from power-up and no host, the image is still running (not in PFU's updater) after 60 s;
   with `PC5` high and no `SET_CONFIGURATION`, it enters the updater 20 s after VBUS appeared.
6. **Hardware, needs the user's OK:** on USB with SW2 on, `AT+MATRIX` while the power button is held; record whether
   (4,14) or (5,14) reads closed. On batteries only, our image keeps typing over Bluetooth for at least 10 min.
7. **Hardware:** `AT+POWER` on USB shows `vbus=1`; unplug USB with batteries fitted (Bluetooth build) and
   `vbus=0 band=` one of the battery bands with `batt_cv` between 400 and 650.
