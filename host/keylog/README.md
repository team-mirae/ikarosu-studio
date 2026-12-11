# KeyLog

A Mac app for testing a keyboard without it touching macOS: it **seizes** the keyboard's input interfaces
(keyboard, mouse, consumer and system control), so no key, shortcut, media or power key reaches the system while
it runs, and logs every event the keyboard sends.

```sh
host/keylog/build.sh                      # build/KeyLog.app (swiftc, ad hoc signed) and the self-test
open host/keylog/build/KeyLog.app
```

- First launch: allow **Input Monitoring** for KeyLog (System Settings → Privacy & Security), then quit and
  reopen it. An ad hoc rebuild may need allowing again; `SIGN_IDENTITY=…` keeps it.
- It picks the ikarosu-studio keyboard (`1209:494C`) if present; any other keyboard can be chosen.
- **Swallow** on: macOS receives nothing from that keyboard. Use another keyboard or the mouse to work the app.
  **Release**, closing the window or quitting gives the keyboard back.
- Each ↓/↑ line: report number, usage name and code. Lines sharing a report number arrived in one report; **⚠**
  marks a report that pressed more than one key (the spill this was built for). **Raw reports** adds each report in
  hex, as the keyboard sent it.
- Vendor interfaces (bada-tide `0xFF00`, Vial `0xFF60`) are left alone, so other tools keep working.
- If another program holds the keyboard (Karabiner-Elements), seizing fails and the log says so; it then only
  listens, and keys still reach macOS.
- **Keyboards may refuse to be seized** by a normal user process: macOS answered `0xE00002C1` (not privileged) for
  the keyboard interface of the HHKB Studio while its mouse interface was seized. KeyLog then listens only and keys
  still reach macOS; the log says so at the top.

## Linux: `linux/keylog.py`

The same capture on a Linux machine (e.g. the ZimaBoard), where nothing important is listening: it grabs the
keyboard's evdev nodes (`EVIOCGRAB`, so its keys reach no console or program), reads the raw reports from `hidraw`,
logs every key down and up, and flags several keys going down within 8 ms. Leaves the vendor interface alone.
Standard library only; needs root.

```sh
sudo python3 host/keylog/linux/keylog.py [--seconds N] [--raw]
```
