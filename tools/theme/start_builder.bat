@rem SPDX-License-Identifier: GPL-3.0-or-later
@rem Copyright (C) 2026 the project HOME authors
@echo off
cd /d "%~dp0"
python builder.py %*
pause
