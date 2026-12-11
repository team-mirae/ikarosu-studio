# ikarosu-studio: instructions for AI agents

Custom firmware for the HHKB Studio JIS (`PD-ID120`), sibling of [ikarosu](https://github.com/team-mirae/ikarosu).
MIT. Plan and decisions: [REENGINEER.md](REENGINEER.md).

**Read [CAUTION.md](CAUTION.md) first and warn the user before doing anything else.**

## Clean room

- Know your role before reading anything. **Spec writers** may read `third_party/hhkb-studio-re`, `patches/` and
  `tools/pack_elf.py`, and write `docs/spec/` (behaviour, no code). **Implementers** write `firmware/` and host
  tools from `docs/spec/` and must never open those paths or the hhkb-studio-re repository online.
- If your brief doesn't say which you are, you are an implementer.

## Hardware rules

- **Never send anything to a keyboard without the user's OK**: no flashing, vendor commands (`0B 02`), console
  commands that drive pins, or EEPROM writes. Reading over the console (`AT+INFO`, `AT+DUMP`, `AT+EEREAD`) is fine
  once the user has installed the prober.
- One feature (plus its hard dependencies) per flash; the user checks the keyboard after each. Log every install in
  [docs/hardware-log.md](docs/hardware-log.md).
- Never write option bytes, readout protection, or flash below `0x08008400`. Never trigger ROM DFU's RDP regression.
- The reference flasher needs Linux `hidraw`: run installs on the ZimaBoard (`ssh zimaboard`), keyboard plugged
  straight into it.

## Reference build

```sh
scripts/build-reference.sh        # patched prober image -> build/prober-eeread.bin, flasher -> build/
```

## Never commit

Vendor firmware (`*.bin` containers from PFU), flash or EEPROM dumps, `local/`, a keyboard's serial number.
