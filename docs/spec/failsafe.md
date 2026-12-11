# Failsafe: every failure ends in PFU's updater

## Purpose

Under RDP 1 the only way to replace an image is PFU's updater, and only a running image (or a power cycle into an
image that cooperates) gets there. Every image MUST therefore reach the updater on its own when it fails, without
host software and without opening the case. This spec lists the paths. "Enter updater" is defined in
[platform.md](platform.md) (hand-over words, then system reset).

CAUTION.md, way back 3: no image goes on a keyboard until every path below is in it.

## Paths

| # | Trigger | Detected by | Result |
|---|---|---|---|
| 1 | Image hangs (main loop stops making progress, interrupts masked, core lockup) | independent watchdog | watchdog reset; next start-up sees its own watchdog and enters the updater |
| 2 | USB never configured | deadline | enters the updater |
| 3 | Fault or unexpected interrupt | exception handlers | enters the updater |
| 4 | User holds Esc at reset or plug-in | start-up check | enters the updater |
| 4b | DIP SW6 ON at start-up | start-up check | enters the updater |
| 5 | Explicit request | `AT+BOOT` on the console ([console.md](console.md)) | enters the updater |
| 6 | Image dies before the watchdog starts | nothing in firmware | SW1 long press → ST ROM DFU → RDP regression (mass erase). Last resort, CAUTION.md way back 4; never without the user |

Path 6 is why start-up must reach the watchdog arm (step 4 in platform.md) with as little code as possible before it.

## 1. Watchdog

- **Timer:** the independent watchdog (IWDG, clocked from LSI), timeout 8 s nominal (LSI 32 kHz; real timeout
  between about 7 and 9 s with LSI tolerance). Option bytes leave it off at reset (`IWDG_SW` = 1), so the image
  starts it.
- **Ownership word** at `0x2000FFF0`: value `0x494B5744` means "this image armed the watchdog and has not left
  deliberately" `(decided)`. Every deliberate exit (enter updater, restart) clears it to 0 before resetting.
- **Decision at start-up**, before arming: if the captured `RCC_CSR` has `IWDGRSTF` set **and** the ownership word
  holds `0x494B5744`, enter the updater at once. Otherwise arm the watchdog and write `0x494B5744`.
  The ownership check keeps a watchdog reset that someone else caused (the updater, if it ever does) from sending a
  freshly installed image straight back.
- **Arming:** start the IWDG, set prescaler and reload, wait for the update flags with a bounded wait (a missing LSI
  must not hang start-up; give up after 10 ms and carry on), then feed once.
- **Feeding:** only from the main loop (or the one task that proves the system is alive), at least every 1 s, never
  from an interrupt handler alone. A command that runs long (`AT+DUMP` of all flash, a stretched I²C transfer) MUST
  keep the feeding path running; no single step may block it for more than 2 s.
- No power-saving mode exists ([platform.md](platform.md)), so the watchdog never needs to be paused.

## 2. USB-configuration deadline

- From start-up, the host has 20 s to configure the device (`SET_CONFIGURATION` with a non-zero value). If it has
  not, enter the updater.
- Once configured, the deadline is gone for the rest of the run: suspend, bus reset, unplug and replug are not
  failures.
- Milestone 1 counts unconditionally. On battery with no USB host this sends the diagnostic image to the updater
  after 20 s; that is accepted for a USB-only diagnostic image. Keyboard images MUST count only while VBUS is
  present: `PC5` as a digital input, high = VBUS ([power.md](power.md#vbus-sense-pc5)); the 20 s restart each time
  VBUS appears and the count stops for good once the host has configured the device. Without this an image on
  batteries ends in the updater 20 s after start and waits there for ever.
- **USB power without a host** (a power bank or charger, observed 2026-12-11): VBUS is present but nothing
  configures the device, so the keyboard enters the updater after 20 s. Kept deliberately `(decided 2026-12-11,
  user)`: counting only once a host has sent a request was considered and declined. On a power bank, use batteries.

## 3. Faults

- HardFault, NMI, MemManage, BusFault, UsageFault and every interrupt vector the image does not use MUST enter the
  updater.
- Any internal "cannot happen" state (failed assertion, exhausted fixed buffer that the design says cannot run out)
  MUST enter the updater rather than spin.
- The handler MUST NOT depend on RAM contents or a deep stack: mask interrupts, write the three words, reset.
- A fault inside the fault handler locks the core; path 1 then catches it.
- Stack overflow SHOULD be caught (an MPU no-access region below the stack, faulting into path 3); otherwise it
  ends in path 1 or 3 by luck.

## 4. Esc at reset `(decided, proposed)`

- After clock set-up, read matrix position (row 0, column 0), which holds Esc in the stock JIS keymap (EEPROM keymap
  layer 0 position (0, 0) is HID usage `0x29`) `(JIS; physical position unverified)`. Row 0 is `PB15`, column 0 is
  `PC15` ([pins.md](pins.md)).
- Method: column 0 as input with pull-up, row 0 as open-drain output driven low, all other matrix pins left in reset
  state; wait at least 50 µs; column reads low = pressed. Take two samples at least 20 ms apart; if both read
  pressed, enter the updater. Return both pins to reset state afterwards.
- Only Esc counts. Any-key detection is rejected: a DIP switch (row 6) or a stuck key would send every start-up to
  the updater, as the reference saw `(US)`.
- Works on a cold plug-in and on a reset (SW1 short press, restart).
- Deliberate addition: the reference prober has no key escape.

## 4b. DIP SW6 `(decided)`

Same check, same time and same method as Esc, on matrix position (6,5) (row `PA15`, column `PC10`): two samples
at least 20 ms apart, both closed → enter the updater. ikarosu's convention: SW6 is the way back that needs no
key and no host. The DIP wiring is `(unverified)`; if (6,5) turns out to read closed with SW6 OFF, every start
lands in the updater, which is safe and shows up at once. Leave SW6 OFF in normal use.

## 5. Explicit request

`AT+BOOT` replies `OK`, waits about 100 ms so the host reads it, then enters the updater ([console.md](console.md)).

## Test hooks (milestone 1)

So that paths 1–3 are proven on hardware before any keyboard image ships, the diagnostic image has
`AT+FAILTEST=<case>` ([console.md](console.md)). Each case ends in the updater; each run is a hardware test that
needs the user's OK and a line in docs/hardware-log.md.

| Case | Behaviour | Expected |
|---|---|---|
| `HANG` | reply `OK`, then mask interrupts and spin without feeding | `04fe:0015`/`0xFF00` appears 7–10 s later |
| `FAULT` | reply `OK`, then execute a permanently undefined instruction | updater within 1 s |
| `LOCKUP` | reply `OK`, then fault with the stack pointer made invalid, so the fault handler itself faults | updater 7–10 s later (core lockup, then path 1) |
| `USB` | reply `OK`, drop the D+ pull-up, stop USB, restart the 20 s deadline as if never configured | updater about 20 s later |

## Edge cases

- Watchdog reset caused by us while the ownership word was somehow cleared: the image starts again normally and
  will hang again; the next watchdog reset finds the word set (the image wrote it at arming). At worst one extra
  boot cycle.
- Power loss: RAM content is undefined but `IWDGRSTF` is clear, so the ownership word is ignored.
- `IWDGRSTF` set with the word clear (someone else's watchdog): normal start.
- A host that never opens the serial port is fine: configuration, not port opening, ends the deadline.
- After the updater is reached through any path, power-cycling without flashing starts the installed image again
  `(US)`. An image that fails every time therefore loops image → updater on each power-up, which is safe.

## Test vectors

1. Start-up decision table:

| `IWDGRSTF` | ownership word | Action |
|---|---|---|
| 1 | `0x494B5744` | enter updater |
| 1 | anything else | arm, start normally |
| 0 | `0x494B5744` | arm, start normally (e.g. SW1 press while running) |
| 0 | anything else | arm, start normally |

2. Hardware sequence (**unverified**, needs the user's OK): install the image; `AT+FAILTEST=HANG`; the updater
   interface appears within 10 s; power-cycle (the image starts again); `AT+FAILTEST=FAULT`; updater within 1 s;
   power-cycle; `AT+FAILTEST=LOCKUP`; updater within 10 s; power-cycle; `AT+FAILTEST=USB`; updater after about
   20 s; power-cycle while holding Esc; updater instead of the console; SW6 ON, power-cycle; updater; SW6 OFF.
   Power-cycle means USB unplugged with no
   batteries fitted, or the power switch.
