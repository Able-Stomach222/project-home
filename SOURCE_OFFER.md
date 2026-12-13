<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 the project HOME authors -->
# Source for `mq_ui` (GNU GPL-3.0-or-later)

The `mq_ui` program that runs on the Disc is free software under the **GNU General Public License,
version 3 or (at your option) any later version** (`ui/COPYING`, `licenses/GPL-3.0.txt`). It is built from
b0hemia's diskOS UI (`ui/`) plus the project HOME changes. You have the right to get its complete
corresponding source, to change it, and to install your changed version on your own Disc.

## Where the source is

The complete corresponding source of every `mq_ui` we publish is in this repository, **https://github.com/Able-Stomach222/project-home**, in the `ui/` folder, at the
git tag named after the release (the release notes give the tag and the build's md5). The current test release is tagged **`v0.1.0-beta`**: https://github.com/Able-Stomach222/project-home/tree/v0.1.0-beta. A release page that offers
the binary offers the matching source there too, next to it (GPL-3.0 section 6(d)). It includes:

- all project code (`ui/*.c`, `ui/*.h`, `ui/Makefile`, `ui/i18n/`), the theme tools (`tools/theme/`), the icon generator
  (`tools/theme/gen_icons.py`), and the font glyph files with the notices in `NOTICE.md`
- the libraries that are linked into the binary, with their licence texts: LVGL, FreeType, mbedTLS, SQLite, libplist,
  SpeexDSP, Monocypher, nanopb, and the others listed in `NOTICE.md` (their source is under `ui/lvgl/` and `ui/third_party/`)
- the scripts used to control the build and install it (`ui/Makefile`, `ui/tools/`, `payload/`, `install.sh`)

## How to build it

```
cd ui
make -j8 STOCK_AV_HEADERS=<path to ffmpeg-4.2.2.tar.xz> mq_ui
```

You need a MIPS (little-endian, musl) cross compiler such as `mipsel-linux-musl-gcc` on your `PATH`; `ui/README.md` describes
the toolchain and `docs/DEV_WORKFLOW.md` the Docker build. `md5sum mq_ui` of a clean build of a tag should match the md5 in
the release notes when built with the same toolchain; if it does not, tell us in an issue.

## How to install your own build (installation information)

The Disc is not locked. Turn on Debug Mode on the Disc, copy your build with SSH, or flash a
signed update with your own keys: `sh ui/tools/owner-keys/diskos-keys.sh` makes the keys, `diskos-sign.sh` signs an
update. A build you put on by hand is replaced by the flashed UI at the next reboot; that is the safety net, not a lock.
`/usr/data/ui2_off` switches the project HOME screens off and gives back the diskOS screens.

## Asking for the source

If you received `mq_ui` without the source, ask for it by opening an issue in this repository. We will send or
link the complete corresponding source for any build we have distributed, at no charge beyond the cost of
physically doing it, for at least three years after we last distributed that build (GPL-3.0 section 6(b)).

## What is not included

FiiO's stock firmware is not part of this project and is never redistributed; the installer reads the copy you
supply. The `diskos-audiodec` helper links against the FFmpeg libraries already on your Disc (see `NOTICE.md`).
