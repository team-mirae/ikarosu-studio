# Hardware log

Every install on real hardware, newest last. Unit: HHKB Studio JIS `PD-ID120B` rev A4 (the only unit so far).

| Date | Image | Host | Result |
|---|---|---|---|
| 2026-12-11 | reference prober + `0001-prober-eeread` (`sha256 ad67a60e…`, 85,918 B) | ZimaBoard (Arch Linux), patched flasher (`0002`) | Installed through PFU's updater after `0B 02`; booted to the CDC console (`1209:0001`) without a replug. `AT+INFO`: RDP 1, `OPTR` `0xfffff8bb`. Full flash dumped twice (CRC `cfb5707b`, identical). I²C scan: `0x08`–`0x0B`, `0x54`, `0x5C`. EEPROM read twice, identical; 32 KiB. |
| 2026-12-11 | stock `MAIN` from `PD-ID120_B209_JP.bin` (93,010 B) | same | `AT+BOOT`, then installed; came back as `04fe:0015` with the stock interfaces. User confirmed typing and Fn work. |
