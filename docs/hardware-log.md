# Hardware log

Every install on real hardware, newest last. Unit: HHKB Studio JIS `PD-ID120B` rev A4 (the only unit so far).

| Date | Image | Host | Result |
|---|---|---|---|
| 2026-12-11 | reference prober + `0001-prober-eeread` (`sha256 ad67a60e…`, 85,918 B) | ZimaBoard (Arch Linux), patched flasher (`0002`) | Installed through PFU's updater after `0B 02`; booted to the CDC console (`1209:0001`) without a replug. `AT+INFO`: RDP 1, `OPTR` `0xfffff8bb`. Full flash dumped twice (CRC `cfb5707b`, identical). I²C scan: `0x08`–`0x0B`, `0x54`, `0x5C`. EEPROM read twice, identical; 32 KiB. |
| 2026-12-11 | stock `MAIN` from `PD-ID120_B209_JP.bin` (93,010 B) | same | `AT+BOOT`, then installed; came back as `04fe:0015` with the stock interfaces. User confirmed typing and Fn work. |
| 2026-12-11 | clean-room diagnostic image `0.1.0+g5967c27` (`sha256 df23d66d…`, 18,666 B), DIP SW1 and SW2 ON | Mac (macOS), `ikflash --execute --pfu-pid 0015` (backup HHKB Hybrid `04fe:0022` attached) | First run: `0B 02` reached stock and the updater came up, but `ikflash` missed it (stale IOKit device list; fixed in the next commit). Second run from the waiting updater: 334 packets, about 2.5 s; came back as `1209:494B` "HHKB Studio diagnostic" without a replug. Console: `AT`, error replies as console.md; `AT+INFO` `optr=fffff8bb`, `rdp=1`, `rcc_csr=1c000602` (SFTRSTF + BORRSTF + PINRSTF: the updater does not clear the flags), `handoff_a=aedeaede`, `handoff_b=00000000`, app record `3d8b1e00 ea480000 0224…` (sum32 and length of the image); `AT+DUMP=08000000,8` `crc32=944234e1`, `AT+DUMP=08006000,20` `ff6cab0b`, `AT+DUMP=08000000,8000` `e856d4b0`. I²C, failsafe tests and the way back to stock not run yet. |
