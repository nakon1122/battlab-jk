@echo off
setlocal
cd /d "%~dp0"
echo BATTLAB CLOUD SCREEN 4.0 inch (ES3C40P, ESP32-S3) update - keeps Wi-Fi, pair code and touch calibration
py -3.11 --version
if errorlevel 1 goto failed
py -3.11 -m esptool version >nul 2>nul
if errorlevel 1 (
 py -3.11 -m pip install esptool==4.5.1
 if errorlevel 1 goto failed
)
set /p BATT_COM=Enter board COM port (e.g. COM6): 
if not defined BATT_COM exit /b 1
py -3.11 -m esptool --chip esp32s3 --port "%BATT_COM%" --baud 460800 write_flash 0x0 firmware\ES3C40_BOOTLOADER.bin 0x8000 firmware\ES3C40_PARTITIONS.bin 0xe000 firmware\BOOT_APP0.bin 0x10000 firmware\BATTLAB_ES3C40_CLOUDSCREEN_APP_UPDATE.bin
if errorlevel 1 goto failed
echo SUCCESS. Settings were kept.
pause
exit /b 0
:failed
echo FAILED. Close serial monitor. Check COM/cable. Hold BOOT and tap RST if needed.
echo If the board does not start after an update, use FLASH_ES3C40_CLOUDSCREEN_WINDOWS.bat (full install).
pause
exit /b 1
