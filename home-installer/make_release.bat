@echo off
rem Builds project-HOME-installer.zip (exe + assets + payload) in the repo root's release\ folder.
rem Run from anywhere; needs Python (py launcher) and internet once for PyInstaller.
setlocal
cd /d "%~dp0"
py -m pip install pyinstaller || goto :fail
py -m PyInstaller --noconfirm --onefile --noconsole --icon assets\app.ico --name home_installer home_installer.pyw || goto :fail
set OUT=..\release\project-HOME-installer
if exist ..\release rmdir /s /q ..\release
mkdir "%OUT%" || goto :fail
copy dist\home_installer.exe "%OUT%\" >nul || goto :fail
xcopy assets "%OUT%\assets\" /e /i /q >nul || goto :fail
xcopy ..\payload "%OUT%\payload\" /e /i /q >nul || goto :fail
powershell -NoProfile -Command "Compress-Archive -Path '%OUT%' -DestinationPath '..\release\project-HOME-installer.zip' -Force" || goto :fail
echo.
echo Done: %~dp0..\release\project-HOME-installer.zip
if not defined NOPAUSE pause
exit /b 0
:fail
echo.
echo FAILED. Read the message above.
if not defined NOPAUSE pause
exit /b 1
