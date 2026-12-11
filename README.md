<p align="center"><img src="docs/logo/ikarosu-studio-icon.svg" width="150" alt="ikarosu-studio"></p>

# イカロスStudio

**ikarosu-studio** is a custom firmware for the **HHKB Studio** (JIS layout, `PD-ID120`),
the sibling of [ikarosu](https://github.com/team-mirae/ikarosu) for the HHKB Professional HYBRID.

**Status:** in progress. The clean-room keyboard firmware (`firmware/`, `make both`) types, with profiles, ANSI mode,
NKRO, bada-tide and Vial; keymaps and control settings (including natural scrolling/pointing per profile) are saved
to the EEPROM. The pointing-stick driver is written and host-tested, not yet tried on the keyboard. Gesture pads and
Bluetooth are not done yet. Plan in [REENGINEER.md](REENGINEER.md); every install in [docs/hardware-log.md](docs/hardware-log.md).

**Keymap editor:** [ikarosu.teammirae.com](https://ikarosu.teammirae.com) (ikarosu's remap app; it picks the Studio's
board when a Studio is connected). Vial and vial.rocks work too.

Read [CAUTION.md](CAUTION.md) before installing anything.

## Repository

| Path | What |
|---|---|
| `third_party/hhkb-studio-re` | reference test firmware and flasher (BSD-3-Clause), pinned; never edited in place |
| `patches/` | our changes to the reference, applied at build time |
| `scripts/build-reference.sh` | builds the patched prober image and the flasher |
| `tools/` | `pack_elf.py` (ELF to PFU updater image), `probe_dump.py` (prober console: flash and EEPROM dumps) |
| `docs/hardware-log.md` | every install on real hardware |
| `docs/spec/` | behaviour specs for the clean-room rewrite (written from the reference; implementers read only these) |
| `firmware/` | clean-room diagnostic image (milestone 1), C, TinyUSB; `make` at the top builds everything |
| `host/` | clean-room host tools: `ikpack` (image packer), `ikflash` (macOS flasher, dry run unless `--execute`), `keylog/` (Mac app that swallows a keyboard and logs every event) |
| `common/`, `tests/` | code shared by firmware and host; host tests for the spec test vectors, QEMU smoke tests |
| `docs/impl/DECISIONS.md` | provenance and the reasons behind each implementation decision |
| `third_party/tinyusb` | TinyUSB 0.21.0 (MIT), USB device stack |

## License

[MIT](LICENSE). Third-party notices: [CREDITS.md](CREDITS.md).

## Logo

[docs/logo/](docs/logo/): the ikarosu melting keycap with the Studio's pointing stick set into its top (light, dark
and adaptive SVGs; PNGs from 16 to 1024 px) and the social preview image.
