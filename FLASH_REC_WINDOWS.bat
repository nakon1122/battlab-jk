@echo off
setlocal
cd /d "%~dp0"
chcp 65001 >nul
echo ============================================
echo  BATTLAB Session Recorder - ติดตั้งเฟิร์มแวร์
echo ============================================
echo ต่อบอร์ด ESP32-S3 เข้าคอมด้วยสาย USB แล้วรอสักครู่
echo (ถ้าไม่เจอบอร์ด: กดค้างปุ่ม BOOT แล้วแตะ RST หนึ่งครั้ง จากนั้นรันไฟล์นี้ใหม่)
echo.
set PY=
py -3.11 --version >nul 2>nul && set PY=py -3.11
if not defined PY ( py -3 --version >nul 2>nul && set PY=py -3 )
if not defined PY ( python --version >nul 2>nul && set PY=python )
if not defined PY (
 echo ไม่พบ Python กรุณาติดตั้งจาก https://www.python.org/downloads/ แล้วติ๊ก "Add python.exe to PATH"
 goto failed
)
%PY% -m esptool version >nul 2>nul
if errorlevel 1 (
 echo กำลังติดตั้งเครื่องมือ esptool ...
 %PY% -m pip install esptool==4.5.1
 if errorlevel 1 goto failed
)
echo กำลังค้นหาบอร์ดและเขียนเฟิร์มแวร์ (ใช้เวลาประมาณ 1-2 นาที) ...
%PY% -m esptool --chip esp32s3 --baud 460800 write_flash 0x0 firmware\BATTLAB_REC_S3_16MB_INSTALL.bin
if errorlevel 1 goto failed
echo.
echo สำเร็จ! กดปุ่ม RST บนบอร์ดหนึ่งครั้ง
echo จากนั้นเชื่อม Wi-Fi ชื่อ BATTLAB-xxxxxx (ไม่มีรหัสผ่าน) หน้าต้อนรับจะเด้งขึ้นเอง
echo หรือเปิด http://192.168.4.1
pause
exit /b 0
:failed
echo.
echo ไม่สำเร็จ: ปิดโปรแกรม Serial Monitor ทุกตัว, ลองเปลี่ยนสาย USB (ต้องเป็นสายที่ส่งข้อมูลได้)
echo หรือกดค้าง BOOT แล้วแตะ RST แล้วรันใหม่
pause
exit /b 1
