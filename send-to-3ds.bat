@echo off
setlocal
set "IP=%~1"
if "%IP%"=="" set /p "IP=3DS IP address: "
if "%IP%"=="" exit /b 1
"%~dp0.tools\msys64\opt\devkitpro\tools\bin\3dslink.exe" -a "%IP%" "%~dp0yandex-music-3ds.3dsx"
pause
