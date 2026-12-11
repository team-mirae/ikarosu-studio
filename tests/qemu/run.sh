#!/bin/sh
# QEMU smoke tests of the diagnostic image's start-up and exit paths (no USB, HSI48 or IWDG in QEMU's STM32L4
# model, so every run is expected to end in the stand-in updater with the "stay in updater" request set).
#   1. normal image: reset entry, crt0, watchdog arm, bounded clock wait gives up -> enter updater
#   2. IK_SMOKE_FAULT image: undefined instruction right after crt0 -> fault handler -> enter updater
#   3. keyboard firmware: same start-up path as 1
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
exit $fail
