@echo off
cd /d "%~dp0"
if not exist "%~dp0tools\flash.ps1" (
 echo Please extract the whole ZIP first: right-click the .zip, Extract All, then run this file again.
 pause
 exit /b 1
)
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\flash.ps1" -Board ES3C40_CLOUDSCREEN -Mode UPDATE
if errorlevel 1 pause
