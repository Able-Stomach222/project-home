#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 the project HOME authors
cd "$(dirname "$0")" && python3 builder.py "$@"
