# Platform: start-up, memory, clocks, resets, hand-over

## Purpose

What every image does from the moment PFU's updater jumps to it until its own code runs, how it uses memory and
clocks, how it reads why the chip reset, and how it hands control back to the updater or restarts. Failure paths
that use these hand-overs are in [failsafe.md](failsafe.md).

## Chip

STM32L433RCT6, LQFP64, Cortex-M4 with FPU, 256 KiB flash, 64 KiB SRAM `(JIS)`. Readout protection level 1:
`FLASH_OPTR` = `0xFFFFF8BB` `(JIS)`. Code running from flash may read all of flash, system memory and RAM under
RDP 1; SWD and ST's ROM DFU may not.

`FLASH_OPTR` `0xFFFFF8BB` decoded (bit positions per RM0394; check against it): RDP `0xBB` (level 1); BOR level 0;
`IWDG_SW` = 1 (the independent watchdog does **not** start by itself at reset); `IWDG_STOP` = `IWDG_STDBY` = 1;
`SRAM2_RST` = 1 (SRAM2 is not erased by a system reset); `nSWBOOT0` = 1 (BOOT0 comes from the `PH3` pin);
`nBOOT0` = `nBOOT1` = 1.

Firmware MUST NOT write option bytes, change RDP, or unlock the flash controller in milestone 1.

## Memory map

| Range | Use |
|---|---|
| `0x08008400` + image | our image ([image.md](image.md)); vector table at `0x08008400` |
| `0x20000000`–`0x2000FFEF` | our RAM: data, bss, heap if any, stacks. The initial SP is at most `0x2000FFF0` |
| `0x2000FFF0`–`0x2000FFF3` | our watchdog-ownership word ([failsafe.md](failsafe.md)) `(decided)` |
| `0x2000FFF4`–`0x2000FFF7` | reserved, untouched |
| `0x2000FFF8`–`0x2000FFFB` | PFU hand-over word A (soft-reset flag) `(stock)` |
| `0x2000FFFC`–`0x2000FFFF` | PFU hand-over word B (boot request) `(stock, US: observed working)` |

- The top 16 bytes MUST NOT be zeroed or initialised by the C runtime, and nothing may be linked there.
- SRAM1 and SRAM2 are contiguous on this part; SRAM2 is not erased by a system reset (option bit above), so the
  hand-over words survive the reset into the updater.
- PFU's updater uses RAM below `0x200091E0` for its stack `(JIS: its initial SP)`; it is not known to touch the top
  16 bytes except to read word B `(likely)`.

## Hand-over words

| Value written | Word | Meaning |
|---|---|---|
| `0xAEDEAEDE` | A (`0x2000FFF8`) | "software reset by the application"; stock writes it before every reset it causes `(stock)` |
| `0x0D15EA5E` | B (`0x2000FFFC`) | "stay in the updater": after the next reset PFU's updater enumerates and waits for a host instead of starting the application `(stock; US and JIS: observed)` |
| `0x00000000` | B | no request: the updater starts the application `(US)` |
| `0xDEADBEEF` | B | stock's own route into ST's ROM DFU. **Our images MUST NEVER write this value**, and MUST NOT act on it if found |

Whether word A matters to the updater is `(open)`; we always write both words, in the order A then B.

## Start-up

What the updater leaves behind is unknown beyond this: it had USB running, may have left interrupts enabled and
SysTick running, and jumps to the reset vector with its own idea of the stack `(likely)`. So, in this order:

1. **Before RAM initialisation:** mask interrupts; disable and clear pending every NVIC line; stop SysTick; point
   `VTOR` at `0x08008400` (do not rely on the updater having done it; the reference read `0x08008400` there `(US)`);
   load SP from the vector table if the reset handler cannot assume the updater did.
2. Initialise RAM (data, bss). The top 16 bytes are left alone.
3. **Capture reset state:** read `RCC_CSR` and keep it for `AT+INFO`; then clear the flags (`RMVF`). Read words A
   and B and keep their values for `AT+INFO`; then write `0` to both.
4. Run the watchdog decision and arm the watchdog ([failsafe.md](failsafe.md)). This MUST happen before any clock
   change, peripheral set-up or anything that can wait on hardware.
5. Clocks (below).
6. Run the Esc-at-reset check ([failsafe.md](failsafe.md)). It comes after the clock set-up because it times its
   samples, and before reaching this point the core runs at whatever clock the updater left.
7. Reset the USB peripheral through RCC, make sure the D+ pull-up is off for at least 10 ms so the host sees a
   detach, then bring up USB from its reset state. (The reference image enumerated straight after the updater's
   jump, without a replug `(JIS)`; the minimum pull-up-off time is `(open)`.)
8. Unmask interrupts and start normal operation.

Every peripheral our image uses MUST be reset through RCC before use, since the updater may have left it running.
Pins the image does not use stay in their reset state ([pins.md](pins.md)).

## Clocks

Requirements, not a recipe:

- The image MUST NOT depend on the external crystal `Y1` in milestone 1 (frequency unverified on JIS; the reference
  reads 12 MHz on US `(US)`): a crystal that does not start would hang before USB is up.
- USB MUST be clocked at 48 MHz from HSI48 with the clock-recovery system trimming it from USB start-of-frame.
- Core clock source and frequency are free. Every clock-ready wait MUST be bounded (at most 100 ms); on timeout the
  image enters the updater ([failsafe.md](failsafe.md)).
- Stock runs 80 MHz from HSI16 through the PLL `(stock)`; the reference ran 16 MHz MSI `(US)`. Either works.
- `PC14`/`PC15` are matrix columns, so there is no LSE crystal. Timekeeping uses SysTick or a timer from the core
  clock; the watchdog runs from LSI.

## No power saving `(decided)`

Deliberate difference from stock. The image MUST NOT enter Sleep, Low-power run, Stop, Standby or Shutdown, MUST
NOT execute `WFI`/`WFE` as an idle measure, MUST NOT lower clocks on USB suspend, and MUST NOT power itself off.
On USB suspend it keeps running at full speed (and answers again on resume). The power switch (hardware) is the only off
switch.

## Reset causes

`RCC_CSR` flags (bit positions per RM0394): `LPWRRSTF` 31, `WWDGRSTF` 30, `IWDGRSTF` 29, `SFTRSTF` 28, `BORRSTF`
27, `PINRSTF` 26, `OBLRSTF` 25, `FWRSTF` 24. Reported raw in `AT+INFO`. Notes:

- A software reset also pulses NRST, so `SFTRSTF` comes with `PINRSTF`.
- PFU's updater does not clear the flags before jumping to us `(US)`; `(open)` on JIS.

## Leaving the image

All three end in a system reset through `AIRCR` (`SYSRESETREQ` with the key, keeping the priority-group field),
with interrupts masked, and never return.

| Action | Words written | Result |
|---|---|---|
| **Enter updater** | ownership word ← 0; A ← `0xAEDEAEDE`; B ← `0x0D15EA5E` | PFU's updater enumerates as `04fe:0015`, usage page `0xFF00`, and waits for a host until flashed or power-cycled `(US, JIS)` |
| **Restart** | ownership word ← 0; A ← `0xAEDEAEDE`; B ← `0` | the updater runs, finds no request and starts our image again `(US; unverified on JIS)` |
| **Power-cycle** (not firmware) | none survive | the updater starts the installed application |

The pins return to their reset state with the system reset, so a bus transfer cut short by a reset releases its
lines.

## Edge cases

- A hand-over word holding a stale request at start-up is cleared in step 3, so it cannot affect a later reset.
- If the updater ever leaves the watchdog running when it jumps to us, the image's own watchdog start (failsafe)
  still works: starting an already-running IWDG and loading the same reload is harmless.
- Writing B = `0x0D15EA5E` without A has worked for stock's second routine `(stock)`; we do not rely on it.

## Test vectors

1. `AT+INFO` on our unit reports `optr=fffff8bb` and `rdp=1` `(JIS)`.
2. `RCC_CSR` decode: `0x14000602` → `SFTRSTF` + `PINRSTF` (seen after the updater started the reference image
   `(US)`); `0x04000602` → `PINRSTF` only (a short press of SW1 `(US)`); `0x24000602` → `IWDGRSTF` + `PINRSTF`
   (watchdog; unverified). The low bits (`0x602`) are oscillator status and are not reset causes.
3. PFU updater vector words, from `AT+DUMP=08000000,8`: `+DUMP: 08000000 e0910020a1010008`
   (SP `0x200091E0`, reset `0x080001A1`) `(JIS)`.
4. After **Enter updater**, the host sees the `0xFF00` interface within 15 s; after **Restart**, the image's own
   USB identity within 15 s (**unverified** for our image).
