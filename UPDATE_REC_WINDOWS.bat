@echo off
setlocal
cd /d "%~dp0"
chcp 65001 >nul
echo อัปเดตเฟิร์มแวร์ Session Recorder - เก็บประวัติและการตั้งค่าไว้ครบ
set PY=
py -3.11 --version >nul 2>nul && set PY=py -3.11
if not defined PY ( py -3 --version >nul 2>nul && set PY=py -3 )
if not defined PY ( python --version >nul 2>nul && set PY=python )
if not defined PY ( echo ไม่พบ Python & goto failed )
%PY% -m esptool version >nul 2>nul
if errorlevel 1 ( %PY% -m pip install esptool==4.5.1 & if errorlevel 1 goto failed )
%PY% -m esptool --chip esp32s3 --baud 460800 write_flash 0x10000 firmware\BATTLAB_REC_S3_16MB_APP_UPDATE.bin
if errorlevel 1 goto failed
echo สำเร็จ ประวัติการบันทึกยังอยู่ครบ กด RST หนึ่งครั้ง
pause
exit /b 0
:failed
echo ไม่สำเร็จ ลองใช้ FLASH_REC_WINDOWS.bat (ติดตั้งใหม่ทั้งหมด จะลบประวัติ)
pause
exit /b 1
