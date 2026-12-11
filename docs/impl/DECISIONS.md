# Implementation decisions: milestone 1 (prober parity)

The engineering record of the clean-room implementation of milestone 1 ([REENGINEER.md](../../REENGINEER.md),
Phase 2): what was built, from which inputs, and why each major choice was made. Code comments cite the decision IDs
below (`D-…`).

## Provenance

- **Who:** an AI implementer, Claude Opus 5.5 (Claude Code), in one session on 2026-12-11, briefed by the repository
  owner as an implementer for milestone 1.
- **Read for the implementation:** `docs/spec/*.md` (the eight milestone-1 specs), `CAUTION.md`, `CLAUDE.md`,
  `REENGINEER.md`. Also opened, outside that list: `README.md`, `AGENTS.md`, `.gitignore`, `.gitmodules` (submodule
  URLs only) and `docs/hardware-log.md` (install results, no code), and the source of TinyUSB 0.21.0 (MIT), which
  REENGINEER.md allows. Two spec-writer commits landed during the session; their diffs were read for
  `docs/spec/firmup.md` (`6371506`) and for `failsafe.md`, `matrix.md` (DIP switches), `console.md` and `eeprom.md`
  (`e4bb605`).
- **Review:** a second implementer-side agent under the same path restrictions reviewed the hardware-facing code
  (registers, start-up order, failsafe paths, I²C pin layer, USB shim). Its findings and what was done about them are
  under D-SW6, D-RESET-ENTRY, D-TICK-CHECK, D-STACK-GUARD and D-CLOCK.
- **Never opened:** `third_party/hhkb-studio-re`, `patches/`, `tools/pack_elf.py` (nor anything else in `tools/`),
  the top-level `build/` and `local/` directories, and the hhkb-studio-re repository online. Directory listings showed
  the names `tools/pack_elf.py`, `tools/probe_dump.py` and `scripts/build-reference.sh`; their contents were not read.
  The optional host tests that take a reference prober image or PFU's container read those files only through our
  own checker, and only when the user points them at a file (`IK_TEST_PROBER_IMAGE`, `IK_TEST_PFU_CONTAINER`); they
  were not run in this session.
- **Not consulted, but disclosed:** register addresses and bit positions in `firmware/platform/regs.h` and
  `firmware/usb/stm32l4xx.h` were written from the implementer's knowledge of ST's RM0394 and ARM's ARMv7-M
  Architecture Reference Manual, without opening those PDFs in the session. They must be checked against the manuals
  (see "Open items"). The implementer is a language model trained on public text and code, which may include public
  firmware for this or similar keyboards; nothing here was retrieved from such a source during the session, and the
  structure follows the specs and the choices below.
- **Third-party code in the image:** TinyUSB 0.21.0 (`third_party/tinyusb`, MIT, unmodified) and libgcc (GCC
  runtime library exception). No ST CMSIS/HAL/LL code, no ARM CMSIS code, no C library.

## What was built

| Path | What | Spec |
|---|---|---|
| `common/crc32.c` | CRC-32 shared by firmware and host | image.md, console.md |
| `host/image.c`, `host/elf.c`, `host/ikpack.c` | image packer and `check` mode | image.md |
| `host/container.c` | PFU container parser and checks | firmup.md |
| `host/firmup.c` | `F7`/`F6` updater protocol, transport-independent | firmup.md |
| `host/usb_macos.c`, `host/ikflash.c` | macOS flasher, dry run by default | firmup.md |
| `firmware/platform/` | vector table, start-up, clocks, time, pins, watchdog, exits | platform.md, failsafe.md |
| `firmware/console/` | line discipline, parser, commands | console.md |
| `firmware/i2c/` | bit-banged master and its PB9/PB8 pin layer | i2c.md, eeprom.md |
| `firmware/usb/` | TinyUSB configuration, descriptors, device-header shim | console.md |
| `tests/` | host tests for every spec test vector that can run without hardware; QEMU smoke tests | all |

## Decisions

### Process and structure

**D-LANG: C everywhere, host tools included.** REENGINEER.md fixes C for the firmware. The host packer and flasher
are C too, so the CRC, the image checks and the protocol code exist once and the flasher can refuse exactly what the
packer refuses. No Python dependency (hidapi bindings) for the flasher: macOS IOKit is called directly.

**D-PORTABLE: hardware-free cores behind link-time interfaces.** The console (`console/port.h`), the I²C master
(`i2c/i2c_hal.h`) and the failsafe decisions (`platform/failsafe_logic.c`) contain no register access. The firmware
links them against the STM32 layer; the host tests link them against a simulation. This is what makes "host tests
for every test vector" possible before any hardware run, and keeps the code a reviewer must check against RM0394
small (`platform.c`, `startup.c`, `i2c_hal_stm32.c`, `main.c`).

**D-LOOP: one thread, a super-loop, no RTOS.** Milestone 1 does one thing at a time (console.md: "one command at a
time"). A single `port_poll()` feeds the watchdog, runs TinyUSB's task, drains USB input and checks the USB deadline;
the main loop and every wait inside a command call it. That makes `port_poll()` "the one task that proves the system
is alive" (failsafe.md section 1): a stuck loop that stops calling it is caught by the watchdog, and no interrupt
feeds the watchdog. FreeRTOS would add a scheduler and a second failure surface for no milestone-1 benefit.

**D-SIM: a bit-level I²C bus simulation for the tests.** `tests/sim.c` models wired-AND lines, START/STOP detection,
the EEPROM (2-byte addressing, bit 15 ignored), the ID page and the four pads (register NACK at `0x20`+, reads from
the last written offset, `0xFF` past 32 bytes, clock stretching, a pad that holds SCL for good). The tests check the
transcripts of i2c.md and eeprom.md, that every SCL phase is at least 5 µs, that the pins end in reset state, that no
data byte is ever written to any device, and that a stretch is never abandoned before 1 s. Two deliberate mutations
of the master (a 5 ms stretch limit; ACK on the last read byte) were confirmed to fail the tests.

**D-QEMU: smoke tests in QEMU's STM32L4 board.** QEMU 11's `b-l475e-iot01a` has no USB, HSI48 or IWDG, so it
cannot run the image to its console. It does run the reset entry, `crt0`, the watchdog arming and the exit path. A
small stand-in for PFU's updater at `0x08000000` (`tests/qemu/stub.S`, QEMU only) starts the image, and after
the image's system reset reports the hand-over words it finds. Two runs: the normal image (its bounded clock wait
gives up in QEMU, so it enters the updater) and a build with an undefined instruction right after `crt0` (fault
handler → updater). Both must show ownership word `0`, A `0xAEDEAEDE`, B `0x0D15EA5E` after the reset.

**D-QEMU-KBD: a QEMU build of the keyboard firmware (`make -C firmware QEMU=1`, never flashed).** `IK_QEMU`
replaces only what QEMU's `b-l475e-iot01a` lacks: clock waits that cannot complete carry on, the CRS is skipped, the
chip UID and flash size are made up, there is no USB (and so no configuration deadline), and the console runs on
USART1 (QEMU's serial0). The I²C pin layer is swapped for a bit-level 24C256 model (`i2c/i2c_hal_qemu.c`) whose
32 KiB QEMU loads at `0x20010000`, so the real I²C master, EEPROM and profile-storage code run against a real dump.
`tests/qemu/kbd_console.py DUMP AT...` drives it; `make qemu` boots it with a blank EEPROM. With `IK_QEMU` 0 every
branch folds away: the hardware image is unchanged. The nRF52 model on USART2 (QEMU's second serial port) is `tests/qemu/nrf52_emu.py`; `bt_e2e.py` drives it.

**D-BT: the Bluetooth link is a portable state machine (`firmware/bt/bt.c`) under a two-function port.**
`bt_port_tx` queues a whole frame or refuses it; `bt_port_pb6` drives the wake line. USART2 runs from its interrupt
through 256-byte rings (`bt_stm32.c`), drained by the main loop; nothing waits. Commands go through an 8-entry queue
with one in flight: a reply is matched by its `cmd` (the mask by link state `05`), 200 ms timeout, one retry for
queries; commands without a reply keep a 20 ms gap, bond erases 1.5 s. Before the nRF52 is present only the
address and version queries are queued; a control used before then sets `need_route`, and the first mask after
presence runs start-up step 7 for the current output. An address frame nobody asked for (the nRF52 rebooted)
restarts at step 6. Key reports keep press order in a 32-entry list and report its first six. Controls 0–9 and 40
reach the keyboard task as `control_req` from `keys.c`; passkey entry is intercepted before key processing, and a key
pressed during it has its release swallowed too. While the output is Bluetooth, USB gets one all-released report of
each kind and nothing more. Power (`power_stm32.c`): `PC5` debounced, the battery measured by a two-state machine
(10 ms settle, then ten conversions); in QEMU, USB power is assumed and the ADC is not touched. Tests: `test_bt`
(every bluetooth.md/power.md vector that runs without hardware), `test_failsafe` (VBUS-gated deadline), `bt_e2e`.

### Image and packer

**D-ELF-PADDR: the packer builds the payload from PT_LOAD segments by physical (load) address.** `.data` is linked in
RAM but loaded from flash; using `p_paddr` places it in the image where `crt0` copies it from. Segments without file
bytes (`.bss`, the stack) are skipped. The link uses `-z max-page-size=8` so the ELF header is not pulled into the
first loadable segment (with the default page size the first segment started at `0x08008000`, which the packer
correctly refused).

**D-CRC: one CRC routine, bitwise.** The DFU suffix CRC is the running register without the final XOR; the console
CRC is zlib's (with it). Both come from `ik_crc32_update`. Bitwise instead of table-driven: 1 KiB less flash, and a
full 256 KiB dump costs well under a second of CPU at 16 MHz, far below what USB output takes.

### Platform

**D-CLOCK: HSI16 straight to SYSCLK, 16 MHz, no PLL.** The spec leaves core clock free but requires bounded waits
and no crystal. HSI16 needs one ready wait; a PLL adds a lock wait, a configuration to get wrong and a flash latency
that must be raised first. 16 MHz is ample for USB FS, 50 kHz bit-banging and hex output. Flash latency is set to 4
wait states before the switch (safe for whatever clock the updater left). Voltage range 1 is then set explicitly
(the 48 MHz USB clock needs it) and only after it has settled does latency come down to 1 (0 would be legal at
16 MHz in range 1; 1 leaves margin for HSI16 tolerance). The review caught that an earlier version lowered the
latency first, which would have been too few wait states had the updater left range 2.

**D-EARLY-WAIT: waits before the clock is known are bounded by iteration count.** Before HSI16 runs, the core speed is
whatever the updater left (up to 80 MHz) and no timer is calibrated. Three waits (flash latency read-back, HSIRDY
and the clock switch) use a 40,000-poll bound: at least ~2 ms at 80 MHz, at most ~60 ms at the 4 MHz reset clock. Both
conditions normally hold within microseconds. All later waits use the SysTick time base with the spec's limits
(100 ms for clocks).

**D-TIME: SysTick for both milliseconds and microsecond delays.** The 1 kHz SysTick interrupt counts milliseconds
(64-bit, read with interrupts masked). Delays poll the SysTick counter itself, so they also work in start-up while
interrupts are still masked (HSI48 wait, the 50 ms USB detach, the Esc samples). No second timer peripheral to reset
and configure; the DWT cycle counter was rejected because it needs the trace block enabled, one more dependency.

**D-WDT-SPLIT: the watchdog is armed in two halves.** Start-up step 4 starts the IWDG, writes prescaler `/64` and
reload `3999` (8.0 s at 32 kHz) and feeds, all before any clock change. The "wait up to 10 ms for the update flags"
of failsafe.md happens after the clock set-up, where 10 ms can be measured. Until the new prescaler lands, the IWDG's
reset defaults give 512 ms, far more than the few LSI cycles the update takes.

**D-EXITS: the exits are assembly that needs no stack and no RAM.** `ik_enter_updater` and `ik_restart` mask
interrupts, write the ownership word, word A and word B by absolute address and request a system reset through
`AIRCR` keeping `PRIGROUP`. Every exception vector except reset, SysTick and USB points at the same code, so a fault
with a corrupt stack pointer still reaches the updater (failsafe.md section 3). Checked in the disassembly and by
the QEMU smoke tests.

**D-RESET-ENTRY: the reset handler does not trust the updater's CPU state.** It masks interrupts, clears `BASEPRI`
and `FAULTMASK`, sets `CONTROL` to privileged/main stack, loads MSP from the linker symbol, clears and disables every
NVIC line, stops SysTick, clears pending SysTick/PendSV, disables the MPU and points `VTOR` at our table before
touching RAM (platform.md step 1). If `IPSR` shows it was entered from inside an exception handler, SysTick and USB
could never interrupt, so it enters the updater at once: visible and recoverable, where a restart would loop and
carrying on would hang with the watchdog fed. The reference image ran after the updater's jump (hardware log), so
this is not expected to trigger.

**D-TICK-CHECK: a backstop for a dead millisecond tick.** Every deadline (USB, lease, output timeouts) runs on the
SysTick interrupt, while the watchdog is fed from the main loop. If the interrupt never ran, the image would sit fed
and deadline-free for good. `port_poll` counts SysTick wraps (`COUNTFLAG`) seen while the millisecond count does not
move; after 2,000 (2 s) it enters the updater.

**D-PERIPH-RESET: which peripherals are reset through RCC.** GPIOA/B/C, USB, CRS: everything the image drives. PWR
is not reset (only VOS and USV are set, and resetting it gains nothing). The flash interface is never reset: it would
drop the wait states under the running code. The IWDG cannot be reset by RCC (and must keep running).

**D-STACK-GUARD: a 32-byte MPU no-access region below the stack.** failsafe.md asks for it (SHOULD). All eight MPU
regions are cleared first, so nothing the updater may have configured comes back when the MPU is enabled. The stack runs
from `0x2000FFF0` down to the guard, which sits right after `.bss`, so the whole free RAM is stack. `AT+DUMP` of our
own RAM reads the guard bytes with the MPU briefly off (interrupts masked), so a RAM dump never faults. Division by
zero traps (`CCR.DIV_0_TRP`) for the same reason: a bug becomes a fault, and a fault becomes the updater.

**D-LOCKUP: `AT+FAILTEST=LOCKUP` sets FAULTMASK before faulting.** The spec asks for a fault with an invalid stack
pointer "so the fault handler itself faults". Our fault handler never touches the stack, so an invalid SP alone may
just reach the updater through path 3 and never test path 1. With FAULTMASK set the execution priority is −1, the
fault cannot be taken, and the core locks up deterministically; the SP is made invalid as well. Only the watchdog ends
it, which is what the test is for.

**D-USB-DETACH: 50 ms with the pull-up off before USB starts.** The spec minimum is 10 ms and the real minimum is
open; 50 ms costs nothing and gives slow hosts a clear detach.

**D-ESC: Esc at reset is on, behind a build switch.** failsafe.md marks it "(decided, proposed)" and lists it as an
open decision for the user. The image does it by default (`ESC_CHECK=1`); `make -C firmware ESC_CHECK=0` builds
without it. Samples: 100 µs after driving row 0, then 20 ms later.

**D-SW6: DIP SW6 at start-up, always on.** failsafe.md section 4b (`decided`, added in spec commit `e4bb605` while
this work was under way, and missing from the first version until the review flagged it): matrix (6,5), row `PA15`,
column `PC10`, the same two samples as Esc. Rows are driven one at a time so a closed switch on one row is never
read as another position (with both rows low, DIP SW1 at (6,0) would read as Esc on column 0). `PA15`'s reset state
is not analog but its JTDI alternate function with pull-up, so it is restored by an RCC reset of GPIOA after the
check rather than by setting a mode. Not behind a switch: the spec decided it.

### Console

**D-LINE-OUT: output lines are all-or-nothing.** A line enters TinyUSB's 512-byte TX FIFO only when it fits whole
with its CR LF; otherwise the writer keeps servicing USB until it does or the timeout (250 ms, 2 s for `AT+DUMP`)
passes, and then drops it. So a line is never cut short, which satisfies console.md's "lines never glue together"
without the repair rule. When USB is not configured the line is dropped at once. TinyUSB's "overwrite the FIFO when
DTR is off" default is disabled: the console works without DTR and never silently loses queued output.

**D-LINE-IN: our own 256-byte input ring.** USB input is drained into it on every poll, also while a command runs;
when it is full further bytes are dropped (console.md: at least 128 bytes, beyond that dropped). Relying on TinyUSB's
FIFO alone would NAK the host instead, which is a different behaviour from the one specified.

**D-PARSE: interpretations where the spec is silent.** A line of spaces is ignored like an empty line; leading and
trailing spaces of a line are ignored; `AT` followed by anything but `+` is `ERROR: unknown command`; a zero-argument
command given `=…` is a usage error; more than 8 arguments is a usage error; pin arguments are checked before numbers
(`ERROR: only PB9,PB8`), numbers before the lease, the lease before the idle check. `AT+HELP` starts with a line for
`AT` itself. `AT+FAILTEST` pauses about 100 ms after `OK` (as `AT+BOOT` does) so the host sees the reply.

### I²C

**D-I2C-BITBANG: bit-banged, not the I2C1 peripheral.** i2c.md allows either. Its hardest rules ("wait up to 1 s on
every stretch, never earlier"; "never clock against a held SCL"; recovery with up to 9 clocks) are direct in a
bit-banged master and awkward with the peripheral's own stretch and timeout logic. 50 kHz is well within what a
16 MHz core can time.

**D-I2C-OD: open-drain by construction.** Each line's output data bit is 0 and its type open-drain, set before the
mode; a bit toggles only the mode between input (released) and output (pulled low). There is no state in which the pin
drives high, whatever the code above does.

**D-I2C-BUDGET: the time budget is checked between steps, never inside a stretch.** A stretch always gets its full
second (i2c.md); `T_op` is checked after each bit-level step, and an overrun runs recovery. A stretch past 1 s is
treated as a held bus: both lines released, no more clocks, no recovery.

### USB

**D-USB-SHIM: a clean-room `stm32l4xx.h` for TinyUSB.** TinyUSB's FSDEV driver includes ST's device header for six
symbols (IRQ type and number, register and packet-memory base addresses, the BCDR pull-up bit, NVIC enable/disable,
barriers). `firmware/usb/stm32l4xx.h` defines exactly those from RM0394 and the ARMv7-M ARM, so no ST or ARM CMSIS
code enters the image and TinyUSB stays unmodified. Its name is TinyUSB's choice; its first lines say it is not ST's.

**D-USB-DESC: IAD-wrapped CDC-ACM, `bcdDevice` 0.01.** CDC uses two interfaces, so the device class is
Miscellaneous/IAD and TinyUSB's CDC descriptor macro supplies the association. Bus-powered, 100 mA, no remote wake-up
(console.md). Serial number string = the chip UID as 24 lowercase hex digits, read at enumeration, never logged.

**D-LIBC: no C library.** The firmware links with `-nostdlib`; `platform/libc.c` provides the five string functions
TinyUSB and GCC need, compiled with `-fno-builtin -fno-tree-loop-distribute-patterns` so GCC cannot turn them into
calls to themselves. `include/libc/` holds the two headers TinyUSB includes. Smaller, and nothing third-party beyond
TinyUSB and libgcc.

### Host flasher

**D-FLASH-DRY: dry run unless `--execute`.** Without the flag the flasher checks the file, prints the plan
(firmup.md "Before sending") and lists the keyboards the OS reports; listing reads the OS registry and sends nothing
to any device.

**D-FLASH-GUARDS: two allow-lists at the transport.** Every 64-byte report passes `ik_firmup_request_allowed` (only
Start at `08 00 84 00`, Send, End and Exit, type `00`), and the vendor report passes `ik_vendor_report_allowed` (only
`0B 02` + 30 zeros; `0B 01` can never be sent). They sit in the macOS transport as well as in the protocol code, so a
future caller cannot bypass them.

**D-FLASH-CLASSIFY: PFU interfaces are classified per USB device.** On the development Mac a second PFU keyboard
(`04fe:0022`) exposes a `0xFF00` interface next to its `0xFF60` one while running its application. A per-interface
rule would have taken it for PFU's updater. A PFU device counts as the updater only if `0xFF00` is its only vendor
page; a device with `0xFF60` is an application. More than one matching keyboard is refused (firmup.md).

**D-FLASH-SELECT: `--pfu-pid` narrows the match to one PFU product ID.** The user's backup keyboard during the
first install is another PFU keyboard (`04fe:0022`), which the one-keyboard rule would refuse. The option is an
explicit user choice; it filters every scan (start, the wait for the updater, the wait for the new image), and
usage pages still decide application vs updater. The Studio JIS is `0015` in both modes `(JIS)`.

**D-FLASH-PRIVACY: no serial numbers or tty names in output.** macOS names CDC ports after the USB serial number, and
ours is the chip UID; the flasher refers to the console by its USB IDs and never prints the path.

**D-FLASH-494C: our keyboard firmware is entered like stock.** Added after spec commit `6371506`: for `1209:494C` the
flasher asks the user to hold A S D F (Vial unlock) and then sends the same `0B 02` report.

## Keyboard firmware, first flash (typing over USB)

Added 2026-12-11 at the user's request after the diagnostic image installed. Read for it: `docs/spec/matrix.md`,
`keymap.md`, `controls.md`, `vial.md` and `vial.json` (its keys only), at commit `e7718a6`, and TinyUSB's HID class.
The USB HID and key-processing specs are still to be written, so the choices below are this implementer's, made
from keymap.md's "QMK semantics" note and the USB HID specification, and are open to revision when those specs land.

**D-KBD-SCOPE: one feature per flash: typing.** This image (`1209:494C`, `make -C firmware KBD=1`) has the matrix
scan and debounce, the default keymap with its four layers, and USB HID keyboard, consumer, system and mouse-button
reports. Not yet: Vial (and with it the `0B 02` route and the presence chord), loading the keymap from the EEPROM,
Bluetooth, pointing stick, gesture pads, LEDs, controls. The built-in default keymap is keymap.md's tables
verbatim; a host test parses the four tables out of keymap.md and compares all 480 entries with the firmware's.

**D-MATRIX-ISR: the scan runs in the 1 kHz SysTick interrupt.** matrix.md requires a full pass at least every 1 ms.
The main loop can be busy for seconds inside a console command, so the scan cannot live there. One pass (7 rows,
50 µs settle each) takes about 0.4 ms of the 1 ms tick at 16 MHz. SysTick runs at the lowest priority so USB
preempts it. Rows are driven by switching their mode between input-with-pull-up and output (output data 0,
open-drain), so a row is never driven high; the same port's other read-modify-writes from main context run with
interrupts masked. The main loop reads the debounced state as a snapshot and turns differences into events, so no
event queue can overflow; a press and release both shorter than a main-loop stall would be missed, which only a
multi-second console command can cause.

**D-KEYS: QMK semantics as keymap.md says, where the spec is silent.** A press resolves to the highest active
layer's non-transparent entry (layer 0 always active) and is remembered; its release undoes exactly that keycode,
whatever the layers are by then. `MO(n)` keys count, so a layer stays while any of its keys is held. Usages are
reference-counted, so two keys sending the same usage release correctly. `0x0100`–`0x1FFF` add their modifiers
with the key. The last consumer (or system) key pressed wins; releasing an older one leaves it. Codes with no
function yet (mouse movement and wheel, custom `0x7E00`–`0x7E28`) do nothing. Per keymap.md layer 1, right Fn
pressed while left Fn is held does nothing (`0000` there); left Fn under right Fn works.

**D-HID: two HID interfaces, NKRO bitmap with boot fallback.** Interface 0 is a boot-subclass keyboard whose report
protocol carries a modifier byte and a 168-bit bitmap (usages `0x00`–`0xA7`), so every key matrix.md promises
("full n-key rollover") reaches the host, including the JIS keys International1–3 and LANG1/2. In boot protocol
(`SET_PROTOCOL 0`, BIOS/firmware setups) it sends the standard 8-byte report, with the phantom state past six keys.
Interface 1 carries, by report ID, the mouse (thumb buttons now, the stick later), consumer control (volume, eject,
media) and system control (power, sleep, wake). QMK's basic codes `0xA5`–`0xBE` map to the usual HID usages.
Reports are state-based and re-sent after (re)configuration or a protocol switch.

**D-KBD-CONSOLE: SW2 adds the console; pad-bus commands stay out.** With DIP SW2 ON at start-up the configuration
gains the CDC console (console.md), so the keyboard can be inspected and sent to the updater with `AT+BOOT`. Per
console.md the keyboard firmware limits bus commands "to what it allows (later spec)": until that spec, none. A
read-only `AT+MATRIX` prints the debounced matrix (matrix.md test vector 3 anticipates a console matrix watch).

**D-KBD-DEADLINE: the USB deadline still counts unconditionally.** failsafe.md section 2 says keyboard images must
count only while VBUS is present, once `PC5` is verified, and must not ship before. This build has no Bluetooth, so
on battery it is useless anyway, and it keeps milestone 1's unconditional deadline: on battery without a host it
enters the updater after 20 s. It is a bench build until the VBUS rule is in.

**D-FLASH-KBD-ENTRY: the flasher finds our keyboard by VID:PID.** `1209:494C` is one entry whatever interfaces it
has; to reach the updater it uses Vial's `0B 02` when the Vial interface exists, else `AT+BOOT` on the SW2 console,
else it asks the user for Esc-at-plug-in or SW6 and waits 60 s.

## Keyboard firmware, second round: profiles, ANSI mode, controls, ordered NKRO, bada-tide

Added 2026-12-11 at the user's request. Read for it, beyond this repository's specs: from team-mirae/ikarosu (the
user's own MIT firmware for the HHKB Hybrid; not the hhkb-studio-re reference) `CLAUDE.md`, `docs/README.md`,
`docs/ansi-mode.md`, `docs/tide.md`, `tide/ikarosu.json`, and the function names of `tools/tide.py` (a grep, to see
it is a self-contained harness). No ikarosu firmware source was opened; the crypto, protocol core and translation
here are written from those documents, FIPS 180-4, RFC 2104 and RFC 8439. The user's decisions (profiles, profile 2's
contents, ANSI entry/exit keys, natural options, RAM-only storage) are recorded in keymap.md, controls.md, tide.md and
REENGINEER.md.

**D-PROFILES: four keymaps in RAM, switched by custom codes.** `ik_profiles_default` builds the four profiles from
keymap.md's tables (profile 2 = profile 1 with its PC bottom row on layers 0 and 1) into RAM (3,840 bytes), where
Vial will later edit them. A press resolves in the profile active at that moment and its release undoes exactly that
action, so switching profiles with keys held never leaves a key stuck. The selection starts at profile 1 at every
power-up (RAM only, by decision).

**D-ANSI: translation at press, from the resolved keycode.** ANSI mode translates the keycode the press resolves to
(so it follows remaps) using ikarosu's table; whether Shift is held (either Shift, physically) is decided at press and
remembered with the action. "Shift lifted" is a counter that clears both Shift bits from the report while such a key
is down. Entering/leaving follows the user's rule (Fn2 + right Shift, or any profile key), not ikarosu's exit keys.

**D-REPORT-ORDER: an ordered report queue, modifiers first.** ikarosu found that macOS reads an NKRO report in usage
order, so a Shift sent in the same report as its key arrives after it (`^ @ :` typed `6 2 ;`). Key processing now
queues complete keyboard reports: a press that adds or lifts modifiers queues "modifiers changed" before "key down",
and its release queues "key up" before "modifiers restored". Plain keys queue one report. The USB side sends one
report per pass in order; if more than 8 wait, the oldest is dropped, so only intermediate steps of a backlog can be
lost, never the final state. This is the "true NKRO" asked for: the bitmap report already carried every key; the
queue makes modifier-dependent keys arrive correctly with it.

**D-CONTROLS: the controls state now exists.** Pads, stick level and acceleration (controls.md 10–39) and the new
natural-scrolling/pointing flags change on their keys and show in `AT+CONTROLS`; nothing consumes them until the pad
and stick drivers exist.

**D-TIDE: our own implementation of tide v2.1, checked against an independent harness.** `firmware/tide/crypto.c`
(SHA-256, HMAC-SHA-256, ChaCha20, constant-time compare) passes the FIPS/RFC test vectors; `firmware/tide/tide.c` is
the portable protocol core. `tests/tide_harness.py`, written from ikarosu's `docs/tide.md` with Python's `hashlib`
and `hmac` and its own ChaCha20 (itself checked against RFC 8439), drives the core through `tests/tide_cli` and checks
pairing, the chord, hello/auth, encrypted state and events, take, lease, replay, refusal, backstop and unpairing. The
transport is a third HID interface (usage page `0xFF00`, 64-byte reports) on `1209:494C`; replies are processed in
the USB task, one at a time, and an event goes out only while no reply waits. Pairing slots are RAM only (by
decision). Randomness comes from the L433's RNG, read with a bounded wait; a clock or seed error makes `hello` answer
1 rather than use weak bytes. The presence chord is A S D F for 2 s with nothing else held; DIP SW1 ON grants at once.

**D-BUDGET: a budget line on every build.** Flash is measured against what the updater may install (158,718 bytes);
RAM (data + bss) against 64 KiB less the 16 reserved bytes and an 8 KiB stack reserve. Over budget fails the build.
At this round: flash 26,590 B (16 %), RAM 7,996 B (13 %).

## Row 2 (PB13)

**D-PA13: hold PA13 low from start-up, as stock does.** On this board PB13 (row 2) reads low at idle unless PA13
(SWDIO, otherwise unused under RDP 1) is driven low; with PB13 low, a closed row-2 switch pulled its column low in
every row's slot. The spec side's reading of stock (matrix.md "Row 2", pins.md "What stock sets up before the first
scan") listed the start-up differences; the first candidate, PA13 push-pull low before the first scan, freed PB13 on
the first try (hardware log). The keyboard firmware sets it in `board_startup()` with a 1 ms settle before the
matrix starts. What PA13 controls on the board is still `(open)`; the diagnostic image does not drive it (it has no
matrix scan).

## EEPROM part

Read for it: *WB24C256 datasheet*, Rev. 1.6, Westberry Tech. (public, westberrytech.com), found from the marking in
eeprom.md. No keyboard-specific source. Its facts are recorded in eeprom.md "Identified".

## Vial and profile storage

Read for it: team-mirae/ikarosu `archived-docs/20261202/spec/vial.md` (its Vial command table, unlock gate and
definition format; no ikarosu source). User decisions: Vial edits the active profile; profiles stored in our own
EEPROM area; EEPROM writes only after a reviewed dump.

**D-VIAL: ikarosu's command set and gate on our matrix, keycodes stored as they arrive.** Same VIA 9 / Vial 6 commands,
gate order, critical-code set, idle lock (10 min) and critical window (10 s) as ikarosu; differences: 8 × 15 matrix
(120 entries per layer), Vial numbering stored without translation (so every code round-trips), writes only at
positions the definition shows (others read back as stored), no macros, combos or encoders yet (counts 0), keymap
reset/EEPROM reset restore the built-in profiles, the bootloader jump enters PFU's updater. The definition is
generated at build time from `docs/spec/vial.json` (`scripts/gen_vial_def.py`), with a 120-bit key mask from its
labels (decals skipped).

**D-PRESENCE-MODULE: one presence module for tide and Vial.** `keyboard/presence.c` holds the chord state for both;
a completed chord unlocks Vial at once (ikarosu), other kinds get a 10 s grant used once. Host tests drive it with
simulated time.

**D-STORE: A/B slots in the blank area, invalidate-then-write.** See keymap.md "Storage". The target slot's magic is
cleared before its data is written, so a half-written slot can never look valid; the newer slot is never touched by
a save. Writes were compiled out until the user reviewed the dumps; on since the user's OK (2026-12-11). Loading runs once in the first keyboard pass, after USB is up; the
keyboard task guards against re-entry because I²C waits poll the system.

**D-EEWRITE: one write function holds every guard; the bus refuses nesting.** `i2c/eeprom.c` is the only caller of
`ik_i2c_write`, and its device address is a constant, so no code path can write `0x5C` (the lock command needs a
data byte to `0x5C`). Range and block checks sit in that function, not in callers, so storage, the console and any
later user share them; host tests try every edge and check that a refused call puts no clock edge on the bus. WP is
held low through the write cycle (the datasheet does not say when WP is sampled; holding it covers both readings).
Any failure is sticky until restart: a wrong guess about the board (WP wiring, a different part) shows up as one
failed chunk, never as a loop. Because waits inside a transfer may run system code (`port_poll` → keyboard task),
`acquire()` refuses a nested transfer (`IK_I2C_BUSY`) without touching the pins, and the keyboard's save waits while
the console holds a lease. The simulator models the datasheet's write behaviour (page buffer with in-page wrap,
commit only on a STOP right after an acknowledged byte, NACK during the write cycle, data NACK with WP high).
Chunks stay 16 bytes although the page is 64: the identification is `(likely)`, and 16 is safe for any page size of
16 or more.

## Control settings record and the pointing stick

Read for it: `docs/spec/stick.md` (spec commit `b5ac5c8`), `controls.md`, `keymap.md`, `pins.md`, RM0394 (EXTI,
SYSCFG, NVIC) and the ARMv7-M ARM (DWT). User decision: natural scrolling and natural pointing are remembered per
profile.

**D-SETTINGS: the `0x3C00` record now exists.** It was specified but never written. Pads, stick level, acceleration
and the per-profile natural flags (bytes 7 and 8, bit `p` = profile `p + 1`) are loaded in the first keyboard pass
and saved 2 s after the last change, one 16-byte chunk with read-back. A failed save is not retried until the next
change, so a failing part is never written in a loop. The selected profile stays RAM-only.

**D-STICK-SPLIT: portable driver, thin pin layer.** `keyboard/stick.c` (state machine, packet assembly, filter,
orientation, retries, statistics) and `keyboard/pointer.c` (curve, levels, Scroll layer, natural flags, remainders)
are integer-only at run time and host-tested against stick.md and controls.md vectors (`test_stick`,
`test_pointer`). The curve is a 257-entry table (first generated on the host, since D-CURVE built on the keyboard).
`keyboard/ps2_stm32.c` is the pin layer.

**D-PS2-PINS: open-drain outputs, BSRR only.** PB4, PB5 and PA1 are set to open-drain outputs (released) once at
start-up and are only changed through BSRR afterwards. The matrix scan (SysTick) and the I2C layer do
read-modify-writes of GPIOB's MODER, so the PS/2 code never writes MODER.

**D-PS2-IRQ: EXTI9_5 at priority 0, USB moved to 4.** stick.md needs the sample within 20 us of the falling edge. The
handler reads IDR first. Frame timing (250 us gap) uses the DWT cycle counter. Host-to-device frames busy-wait: up to
15 ms for the first clock with interrupts on, then the rest of the frame (about 2 ms, each edge bounded by 250 us)
with interrupts masked, so a USB interrupt cannot stretch a clock phase. Every wait also has an iteration bound in
case the cycle counter does not run.

**D-STICK-START: the stick starts on the first keyboard pass.** That is after USB and the watchdog are up
(stick.md "Ours", step 2). Motion goes into the mouse report on interface 1. Consumer and system changes now go
before the mouse in the shared endpoint's one-report-per-pass order, so continuous motion cannot starve them. With no
host mounted, motion is dropped.

**D-STICK-LENIENT: start-up replies are recorded, not required.** On the JIS unit the stick sends its power-on
`AA 00`, accepts `FF` at the line level (clock and ack), and then sends nothing within the 25 ms stick.md allows
(hardware log, diagnostic build `g36250e1`). Stock never checks these replies. So after `FF` the driver collects
what arrives for up to 1 s, then sends `F4` and waits up to 100 ms for `FA`, and uses the stick either way. Only a
send that fails at the line level (no clock, no ack) fails an attempt. Missing replies show as `fail=` and the bytes
as `seen=` in `AT+STICKINFO`.

**D-STICK-SCROLL: scroll factor 1/50, not 0.4.** controls.md's 0.4 would give up to about 480 wheel steps/s at
`M` = 1,200. The Scroll layer uses stock's ratio (0.02) instead; the user found it right on hardware.

**D-CURVE: the user's shape, tabulated on the keyboard, tunable live.** The user asked for "very slow, accelerating
rapidly then plateauing". The curve is now `fine × x^exp` blended by a smoothstep into the plateau at `M`
(controls.md). Full scale moved from 45 to 80 because the JIS stick measured `max_m` = 84 at a hard push, so the
old curve sat at top speed over most of the push range. `M` stays 1,200 (the user found the speed good). The
firmware builds the 257-point table itself, with its own `ln`/`exp` series in double precision (libgcc soft
float, no C library), when the parameters change. Host tests check those against libm to 1e-9.
`AT+STICKTUNE` changes the parameters in RAM.

**D-CURVE-SAVED: the user's tuning is built in; acceleration off is the first build.** After live tuning and a
10-agent emulator review (the old narrow knee was a two-speed switch that tremor crossed; tests/stickemu.c), the
user kept `FS=80 M=1680 DZ=60 FINE=100 EXP=1300 KNEE=700 WIDTH=360` and asked for it as the default, with
acceleration off bringing back the first build's mousemaster curve (fixed, its own table) instead of the linear
mode. The Scroll layer got its own curve of the same shape in notches/s (the review found the shared curve left no
medium scroll speed), replacing the fixed scroll ratio.

## Verification status

| Check | Result |
|---|---|
| `make test` (host): image, protocol, container, console, I²C, EEPROM, failsafe vectors | 305 checks pass |
| Independent review of the hardware-facing code | no brick risk found; one missing path (SW6) and three robustness gaps, all fixed |
| image.md vectors 1 and 4; firmup.md vectors 1, 2, 5 (headers), 6 and the framing of 3 and 4 | pass |
| image.md vectors 2 and 3, firmup.md 3–5 against the real files | need `IK_TEST_PROBER_IMAGE` / `IK_TEST_PFU_CONTAINER`; not run |
| console.md, i2c.md (1–7), eeprom.md vectors on the simulated bus | pass |
| `make qemu`: reset entry → watchdog arm → exit; fault → exit | pass |
| Static checks of the image: vectors, no `WFI`/`WFE`, no flash key/option registers, no `0xDEADBEEF` | pass |
| `ikflash` dry run on macOS | prints the plan; finds the attached keyboards; sends nothing |
| Diagnostic image on the keyboard | installed 2026-12-11; console vectors match (docs/hardware-log.md) |
| Keyboard firmware, host: debounce, keymap (all 480 entries against keymap.md), layers, HID reports, console | pass (`test_keyboard`, `test_console_kbd`) |
| Keyboard firmware in QEMU: start-up and exit | pass |
| Keyboard firmware on the keyboard | installed; every key, profiles and ANSI mode checked; row-2 spill fixed by D-PA13 (docs/hardware-log.md) |
| Profiles, ANSI mode, report order, controls (host) | pass (`test_keyboard`, 618 checks; `test_console_kbd`) |
| Settings record, pointer curve and motion, stick driver over a simulated stick (host) | pass (`test_vial`, `test_pointer`, `test_stick`, `test_console_kbd`) |
| Stick driver on the keyboard | not yet |
| Crypto (FIPS 180-4, RFC 4231, RFC 8439 vectors) and tide against an independent Python harness | pass (`test_crypto`, `tide_harness`, 99 checks) |

## Open items

1. **Check `regs.h` and the shim against RM0394 and the ARMv7-M ARM** before the first install.
2. **Hardware runs**, in this order, each with the user's OK and a line in docs/hardware-log.md: install and console
   (`AT`, `AT+INFO`, `AT+DUMP=08000000,8000` → `crc32=e856d4b0`); `AT+BOOT` back to stock; then the failsafe sequence
   of failsafe.md vector 2; then the bus (`AT+SCAN`, EEPROM reads, compared with the earlier dump).
3. The Esc-at-reset decision is still the user's (on by default here).
4. A Linux `hidraw` transport for `ikflash` (firmup.md says macOS first, Linux too).
5. Spec conflict for the spec writers: pins.md still lists `PA15` and `PC10` as untouched in milestone 1, while
   failsafe.md 4b (newer) drives them in the start-up check. The code follows failsafe.md.
6. Path 1 (watchdog → updater) relies on PFU's updater leaving `RCC_CSR` uncleared before it starts the image; that
   is `(open)` on JIS. If it clears the flags, a hang loops image → watchdog reset → image instead of reaching the
   updater. The `AT+FAILTEST=HANG` run will show which.
