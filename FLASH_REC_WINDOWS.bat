@echo off
setlocal
cd /d "%~dp0"
echo ===== BATTLAB Session Recorder - INSTALL =====
echo Connect the ESP32-S3 board with a USB cable. Please wait...
set PY=
py -3.11 --version >nul 2>nul
if not errorlevel 1 set PY=py -3.11
if defined PY goto havepy
py -3 --version >nul 2>nul
if not errorlevel 1 set PY=py -3
if defined PY goto havepy
python --version >nul 2>nul
if not errorlevel 1 set PY=python
if defined PY goto havepy
echo Python not found. Install from https://www.python.org/downloads/ and tick "Add python.exe to PATH".
goto failed
:havepy
%PY% -m esptool version >nul 2>nul
if errorlevel 1 %PY% -m pip install esptool==4.5.1
if errorlevel 1 goto failed
echo Searching for the board and writing firmware (1-2 minutes)...
%PY% -m esptool --chip esp32s3 --baud 460800 write_flash 0x0 firmware\BATTLAB_REC_S3_16MB_INSTALL.bin
if errorlevel 1 goto failed
echo.
echo SUCCESS. Press the RST button on the board once.
echo Then join Wi-Fi "Battlab recorder" (no password) or open http://192.168.4.1
pause
exit /b 0
:failed
echo.
echo FAILED. Close any Serial Monitor, try another USB data cable,
echo or hold BOOT, tap RST, release BOOT and run this file again.
pause
exit /b 1
