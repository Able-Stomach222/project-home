#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 the project HOME authors
# themecheck.sh: every theme gate in one go. Exits non-zero on the first failure.
#   1. registry: elements.json, ui2_slots.h, ELEMENTS.md, limits, labels/boxes on the template, designer layout all agree
#   2. Default theme builds and the player's own validator accepts it
#   3. static fidelity: Default vs stock on every screen (each under 1% of the round screen)
#   4. motion fidelity: 55 frames of swipes, presses, toggles, animations (each under 1%)
#   5. power: Default vs Test (the theme system can change what Default leaves as stock)
# usage: tools/theme/themecheck.sh   (needs the simulator in $SIM_DIR (default ./sim), built: ./build.sh there)
set -e
T=$(cd "$(dirname "$0")" && pwd); S=${SIM_DIR:-sim}
cd "$T"; python3 check_registry.py
rm -rf /tmp/dflt && python3 export_default.py /tmp/dflt | grep -E "OK|rror|REFUS"
python3 "$S/mktest.py" /tmp/tst | tail -1
cd "$S"; ./diff_default.sh /tmp/dflt/Default
python3 diff_motion.py /tmp/dflt/Default | tail -1
python3 compare.py | tail -2
