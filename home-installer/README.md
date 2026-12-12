# project HOME installer

A small Windows window (Python + Tkinter) that wraps b0hemia's
`diskos-installer-cli.exe` and flashes the project HOME UI onto a FiiO Snowsky Disc.

What it does, in order:
1. Finds `diskos-installer-cli.exe` (put it next to this script, or in Downloads).
2. Finds the official FiiO V2.57 firmware zip, or downloads it from FiiO if it is missing.
   The zip is checked by size and SHA-256 and nothing else is accepted.
3. Checks that `payload/mq_ui` and `payload/diskos-root.pub.pem` are the exact files this
   installer was built for (SHA-256).
4. Runs `diskos-installer-cli install --firmware ... --ui ... --ota-key ... --variant public -y`.

Only V2.57 is tested. Read `RECOVERY.txt` in the repo root before flashing.

Run from source: `py home_installer.pyw` (the `payload/` folder at the repo root is used).
Build an exe: `build_exe.bat`.

The hashes near the top of `home_installer.pyw` (`UI_SHA256`, `KEY_SHA256`) must be updated
whenever `payload/mq_ui` changes.

## Licence

GPL-3.0-or-later, same as the rest of this repository. `assets/Doto-*.ttf` is the Doto font under
the SIL Open Font License (`assets/Doto-OFL.txt`). The installer downloads nothing except the
pinned FiiO firmware file.
