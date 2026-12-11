#!/bin/sh
# QEMU smoke tests of the diagnostic image's start-up and exit paths (no USB, HSI48 or IWDG in QEMU's STM32L4
# model, so every run is expected to end in the stand-in updater with the "stay in updater" request set).
#   1. normal image: reset entry, crt0, watchdog arm, bounded clock wait gives up -> enter updater
#   2. IK_SMOKE_FAULT image: undefined instruction right after crt0 -> fault handler -> enter updater
#   3. keyboard firmware: same start-up path as 1
#   4. QEMU build of the keyboard firmware (make -C firmware QEMU=1): boots to its console on serial0 with a blank
#      simulated EEPROM; kbd_console.py runs it with any EEPROM dump (local/eeprom, never committed)
#   5. the same build with the nRF52 emulator (nrf52_emu.py) on USART2: bt_e2e.py
set -eu
here=$(cd "$(dirname "$0")" && pwd)
fw="$here/../../firmware"
out="$here/build"
mkdir -p "$out"
arm-none-eabi-gcc -mcpu=cortex-m4 -mthumb -nostdlib -Wl,-Ttext=0x08000000 -Wl,-e,0x08000000 -o "$out/stub.elf" "$here/stub.S"
make -s -C "$fw" build/ikarosu-diag.elf >/dev/null
cp "$fw/build/ikarosu-diag.elf" "$out/normal.elf"
make -s -C "$fw" B=build/smoke B_EXTRA=-DIK_SMOKE_FAULT build/smoke/ikarosu-diag.elf >/dev/null
cp "$fw/build/smoke/ikarosu-diag.elf" "$out/fault.elf"
make -s -C "$fw" KBD=1 build/kbd/ikarosu-kbd.elf >/dev/null
cp "$fw/build/kbd/ikarosu-kbd.elf" "$out/kbd.elf"
want="after reset: own A B = 00000000 aedeaede 0d15ea5e "
fail=0
for t in normal fault kbd; do
    got=$(timeout 20 qemu-system-arm -M b-l475e-iot01a -nographic -semihosting-config enable=on,target=native \
        -kernel "$out/stub.elf" -device loader,file="$out/$t.elf" 2>&1) && rc=0 || rc=$?
    if [ "$got" = "$want" ] && [ $rc -eq 0 ]; then
        echo "qemu $t: ok ($got)"
    else
        echo "qemu $t: FAILED (exit $rc): $got"
        fail=1
    fi
done
head -c 32768 /dev/zero > "$out/blank-eeprom.bin"
got=$(python3 "$here/kbd_console.py" "$out/blank-eeprom.bin" AT+STORE 2>&1) || true
case "$got" in
*"load_error=0 stored=-,-,-,-"*OK*) echo "qemu kbd console: ok (AT+STORE, blank EEPROM)" ;;
*) echo "qemu kbd console: FAILED: $got"; fail=1 ;;
esac
if python3 "$here/bt_e2e.py" > "$out/bt_e2e.log" 2>&1; then
    echo "qemu bt e2e: ok (nRF52 emulator on USART2)"
else
    echo "qemu bt e2e: FAILED"; cat "$out/bt_e2e.log"; fail=1
fi
exit $fail
