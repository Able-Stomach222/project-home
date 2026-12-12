@echo off
rem Builds home_installer.exe (double-clickable, no console). Needs Python and internet once.
rem Keep the assets and payload folders next to the exe (copy payload\ from the repo root).
py -m pip install pyinstaller
py -m PyInstaller --onefile --noconsole --icon assets\app.ico --name home_installer home_installer.pyw
echo.
echo Done: dist\home_installer.exe
pause
