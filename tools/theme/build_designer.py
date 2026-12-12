#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 the project HOME authors
"""build_designer.py: designer.src.html + elements.json -> designer.html (one self-contained page). The page's piece list, sizes and limits all come from the registry."""
import json, os
h = os.path.dirname(os.path.abspath(__file__)); src = open(os.path.join(h, 'designer.src.html')).read()
out = src.replace('/*@REGISTRY@*/null', open(os.path.join(h, 'elements.json')).read().strip())
assert '/*@REGISTRY@*/' not in out; open(os.path.join(h, 'designer.html'), 'w').write(out); print('designer.html', len(out), 'bytes')
