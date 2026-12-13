# project HØME

A free custom interface for the **FiiO Snowsky Disc** (1.8" round screen), built on
[diskOS](https://github.com/b0hemia/diskOS) by b0hemia. project HØME replaces the diskOS UI (`ui/`) with its own
screens, themes and fonts. The installer, flashing tools and most of the repository come from diskOS and keep their
original licences and credits.

> **Status: v0.1.0-beta, a test build.** Expect rough edges. Flashing a Disc can fail and needs a computer, a USB data cable,
> and the official FiiO V2.57 firmware zip. Read [RECOVERY.txt](RECOVERY.txt) before you flash.

Not affiliated with or endorsed by FiiO or Snowsky.

## What is here

| Path | What it is |
|---|---|
| `ui/` | The project HØME player UI (`mq_ui`), GPL-3.0-or-later. Build instructions in `docs/DEV_WORKFLOW.md`. |
| `payload/` | The prebuilt `mq_ui` that the installer flashes, and the public update key. |
| `tools/theme/` | The theme pipeline: template sheet, designer, checker. |
| `ui/tools/` | Signing and release scripts for in-app updates (`owner-keys`, `release`). |
| everything else | diskOS: the installer, flashing code, docs and website, by b0hemia, under the licences in `LICENSE`, `NOTICE.md` and `licenses/`. |

## Source code

Every released `mq_ui` is built from the source in this repository at the git tag named after the release.
[SOURCE_OFFER.md](SOURCE_OFFER.md) says how to rebuild it and check the hash. The first release is tag `v0.1.0-beta`.

## Updates

The Disc checks this repository's latest GitHub release. Settings > Device > Update diskOS shows what it found, and
Settings > Device > Allow diskOS Updates turns downloads on or off. Updates are signed; the Disc accepts only bundles
signed by this project's key.

## Licences and credits

- `ui/` (project HØME UI): GPL-3.0-or-later, see `ui/COPYING`. Fonts, libraries and patches are listed in `NOTICE.md`.
- Installer and tools from diskOS: MIT, see `LICENSE`.
- diskOS is by [b0hemia](https://github.com/b0hemia/diskOS). The original README is kept in `docs/diskOS-README.md`.

## Security

See [SECURITY.md](SECURITY.md).
