# Credits

- **[hhkb-studio-re](https://github.com/Larandar/hhkb-studio-re)** by larandar (BSD-3-Clause): the HHKB Studio
  reverse-engineering dossier, PFU updater protocol, prober test firmware and flasher. Used here as the reference
  (`third_party/hhkb-studio-re`, with `patches/`). `tools/pack_elf.py` is a Python port of its
  `toolkit/lib/pack.nu` and carries its notice.
- **[dmk](https://github.com/aroum/dmk)** by aroum (MIT): the HHKB Studio hardware and backup notes that pointed
  to the I²C EEPROM and the usage-page rule for telling the app from the updater.
- **[TinyUSB](https://github.com/hathach/tinyusb)** by Ha Thach and contributors (MIT): the USB device stack in
  our firmware (`third_party/tinyusb`, 0.21.0, unmodified).
- PFU Limited makes the HHKB Studio. Its firmware is not in this repository.
