# bada-tide on the keyboard firmware

## Purpose

Let a bada harness (an IME) learn and take the language keys of the keyboard firmware (`1209:494C`), as it does on
ikarosu. `(decided 2026-12-11, user)`

## Protocol

**bada-tide v2.1 as team-mirae/ikarosu `docs/tide.md` specifies it** (pairing, hello/auth challenge-response,
state, lease, take, encrypted key events, status codes, wire format, crypto). That document is part of this spec by
reference; only the differences below apply here.

## Differences on the HHKB Studio

- **Transport:** a vendor HID interface of the keyboard firmware: usage page `0xFF00`, usage `0x01`, 64-byte input
  and output reports, no report ID; VID:PID `1209:494C`. It speaks only tide: any request on it with a command
  other than `0xF1` is the backstop (lease ends, `hello`/`auth` answer 4 for 10 s) and gets no reply. Our flasher
  matches PFU's updater by VID `0x04FE` only ([firmup.md](firmup.md)), so this interface is never taken for it.
- **Pairing slots in RAM only** `(decided 2026-12-11, user)`: up to 4 keys, lost at power-off, until EEPROM writes
  are allowed ([eeprom.md](eeprom.md)); then they move to the EEPROM.
- **Presence chord** ([vial.md](vial.md#presence-chord)): A S D F held 2 s with every other key released, or DIP SW1
  ON (grants at once). A pairing or unpair-all request without a grant answers 5 and is recorded as pending for
  15 s; completing the chord in that time grants it for 10 s, and the same request sent again goes through.
- **Refusal:** while ANSI compatibility mode is on ([controls.md](controls.md#ansi-compatibility-mode)). No
  Bluetooth yet, so no Bluetooth refusal.
- **Randomness:** the STM32L433's RNG (clocked from the 48 MHz USB clock); if it fails, `hello` answers 1.
- **Key events and take** use the keyboard reports as sent after the keymap, profile and ANSI translation (the
  usages `0x35 0x8B 0x8A 0x88 0x91 0x90 0x39`). Taken usages are left out of both the NKRO and the boot report.
- **Host side:** the translator `tide/ikarosu-studio.json` (ikarosu's with this VID:PID).

## Test vectors

1. Host: a harness written from ikarosu's `docs/tide.md` with standard-library SHA-256/HMAC and its own ChaCha20
   pairs, authenticates, sends `state`, decrypts replies and key events, and sees take, lease expiry, counter
   replay, bad tags, refusal, backstop, unpair one and unpair all behave as that document says.
2. Hardware (needs the user's OK): ikarosu's `tools/tide.py` with the VID:PID changed pairs (SW1 ON), holds a
   session with 3 renewals and sees it expire.
