# BATTLAB: installs the firmware over USB. No Python needed, finds the COM port by itself.
param([string]$Board, [string]$Mode)
$ErrorActionPreference = 'Continue'
$root = Split-Path -Parent $PSScriptRoot
Set-Location -LiteralPath $root
$tool = Join-Path $PSScriptRoot 'esptool.exe'
$T = @{
  'S3'                 = @{ n = 'บอร์ด ESP32-S3 (ไม่มีจอ)';      chip = 'esp32s3'; f = 'BATTLAB_S3_BLEFIX_INSTALL.bin';          a = 'BATTLAB_S3_APP_UPDATE.bin';                 p = 'S3';     o = '0x0' }
  'CYD35'              = @{ n = 'จอ CYD 3.5 นิ้ว ต่อ BMS ตรง';   chip = 'esp32';   f = 'BATTLAB_CYD35_INSTALL.bin';              a = 'BATTLAB_CYD35_APP_UPDATE.bin';              p = 'CYD';    o = '0x1000' }
  'CLOUDSCREEN'        = @{ n = 'จอ Cloud Screen 3.5 นิ้ว (CYD)'; chip = 'esp32';   f = 'BATTLAB_CLOUDSCREEN_INSTALL.bin';        a = 'BATTLAB_CLOUDSCREEN_APP_UPDATE.bin';        p = 'CYD';    o = '0x1000' }
  'ES3C40'             = @{ n = 'จอ 4 นิ้ว ES3C40P ต่อ BMS ตรง'; chip = 'esp32s3'; f = 'BATTLAB_ES3C40_INSTALL.bin';             a = 'BATTLAB_ES3C40_APP_UPDATE.bin';             p = 'ES3C40'; o = '0x0' }
  'ES3C40_CLOUDSCREEN' = @{ n = 'จอ Cloud Screen 4 นิ้ว (ES3C40P)'; chip = 'esp32s3'; f = 'BATTLAB_ES3C40_CLOUDSCREEN_INSTALL.bin'; a = 'BATTLAB_ES3C40_CLOUDSCREEN_APP_UPDATE.bin'; p = 'ES3C40'; o = '0x0' }
  'ES3C40_SERVICE'     = @{ n = 'จอ 4 นิ้ว ES3C40P - เครื่องช่าง Service'; chip = 'esp32s3'; f = 'BATTLAB_ES3C40_SERVICE_INSTALL.bin'; a = 'BATTLAB_ES3C40_SERVICE_APP_UPDATE.bin'; p = 'ES3C40'; o = '0x0' }
  'CYD35_SERVICE'      = @{ n = 'จอ CYD 3.5 นิ้ว - เครื่องช่าง Service'; chip = 'esp32';   f = 'BATTLAB_CYD35_SERVICE_INSTALL.bin'; a = 'BATTLAB_CYD35_SERVICE_APP_UPDATE.bin'; p = 'CYD'; o = '0x1000' }
}
$b = $T[$Board]
function Ask([string]$text, [string]$buttons, [string]$icon) { # message window: Thai shows right on every Windows
  if ($env:BATTLAB_TEST) { Write-Host "[$buttons] $text"; return $env:BATTLAB_TEST }
  Add-Type -AssemblyName System.Windows.Forms
  $top = New-Object System.Windows.Forms.Form -Property @{ TopMost = $true }
  $r = [System.Windows.Forms.MessageBox]::Show($top, $text, 'BATTLAB', $buttons, $icon)
  $top.Dispose()
  return "$r"
}
function Ports { # USB serial ports only (Bluetooth ports are left out)
  if ($env:BATTLAB_PORTS) { return @($env:BATTLAB_PORTS -split ';' | ForEach-Object { [pscustomobject]@{ com = ($_ -replace '.*\((COM\d+)\).*', '$1'); name = $_ } }) }
  $l = @(Get-CimInstance Win32_PnPEntity -ErrorAction SilentlyContinue | Where-Object { $_.Name -match '\(COM\d+\)' -and $_.PNPDeviceID -notmatch '^BTH' })
  $u = @($l | Where-Object { $_.PNPDeviceID -match '^(USB|FTDIBUS)' })
  if ($u.Count) { $l = $u }
  return @($l | ForEach-Object { [pscustomobject]@{ com = ($_.Name -replace '.*\((COM\d+)\).*', '$1'); name = $_.Name } })
}
if (-not $b) { [void](Ask 'ไม่รู้จักบอร์ดนี้' 'OK' 'Error'); exit 1 }
if ($Mode -eq 'FLASH') { $need = @($b.f) } else { $need = @("$($b.p)_BOOTLOADER.bin", "$($b.p)_PARTITIONS.bin", 'BOOT_APP0.bin', $b.a) }
foreach ($x in $need) {
  if (-not (Test-Path -LiteralPath (Join-Path 'firmware' $x)) -or -not (Test-Path -LiteralPath $tool)) {
    [void](Ask "ไฟล์ไม่ครบ`n`nคลิกขวาที่ไฟล์ .zip แล้วเลือก แตกไฟล์ทั้งหมด (Extract All) จากนั้นเปิดไฟล์ .bat จากโฟลเดอร์ที่แตกออกมา" 'OK' 'Error'); exit 1
  }
}
Write-Host "BATTLAB  $Board  $Mode"
if ($Mode -eq 'FLASH') {
  $r = Ask "ติดตั้งใหม่ทั้งหมด: $($b.n)`n`nจะล้าง Wi-Fi และการจับคู่ในบอร์ด ต้องตั้งใหม่`nถ้าต้องการเก็บค่าเดิม ให้กด No แล้วเปิดไฟล์ UPDATE_$($Board)_WINDOWS.bat แทน`n`nติดตั้งใหม่ทั้งหมดเลยไหม" 'YesNo' 'Question'
  if ($r -ne 'Yes') { exit 0 }
}
while ($true) {
  $l = @(Ports)
  if (-not $l.Count) {
    $r = Ask "ไม่พบบอร์ด`n`n1. เสียบสาย USB ที่ส่งข้อมูลได้ (ไม่ใช่สายชาร์จอย่างเดียว)`n2. ลองเปลี่ยนช่อง USB`n3. ถ้ายังไม่พบ ให้ลงไดรเวอร์ CH340`n`nเสียบแล้วกด Retry" 'RetryCancel' 'Warning'
    if ($r -ne 'Retry') { exit 1 }
    continue
  }
  $com = $l[0].com
  if ($l.Count -gt 1) { # more than one device: never guess, the wrong board could be erased
    Write-Host ''
    for ($i = 0; $i -lt $l.Count; $i++) { Write-Host "  $($i + 1) = $($l[$i].name)" }
    Write-Host ''
    [void](Ask "พบอุปกรณ์ USB $($l.Count) ตัว`n`nกด OK แล้วพิมพ์ตัวเลขของบอร์ดในหน้าต่างสีดำ แล้วกด Enter`n(ถ้าไม่แน่ใจ ให้ถอดอุปกรณ์อื่นออกก่อน)" 'OK' 'Information')
    if ($env:BATTLAB_PICK) { $k = $env:BATTLAB_PICK } else { $k = Read-Host 'Number' }
    $n = 0
    if (-not [int]::TryParse("$k", [ref]$n) -or $n -lt 1 -or $n -gt $l.Count) { continue }
    $com = $l[$n - 1].com
  }
  Write-Host "Port $com"
  $ok = $false
  foreach ($baud in '460800', '115200') {
    if ($Mode -eq 'FLASH') { $w = @('0x0', "firmware/$($b.f)") }
    else { $w = @($b.o, "firmware/$($b.p)_BOOTLOADER.bin", '0x8000', "firmware/$($b.p)_PARTITIONS.bin", '0xe000', 'firmware/BOOT_APP0.bin', '0x10000', "firmware/$($b.a)") }
    & $tool --chip $b.chip --port $com --baud $baud write_flash @w
    if ($LASTEXITCODE -eq 0) { $ok = $true; break }
  }
  if ($ok) {
    if ($Mode -ne 'FLASH') { $m = 'Wi-Fi และการจับคู่ยังอยู่เหมือนเดิม' }
    elseif ($Board -match 'SERVICE') { $m = "พร้อมใช้งาน: เปิดเครื่อง แตะค้นหา BMS แล้วเริ่มตรวจได้เลย (ปุ่มขวาบนสลับไทย/อังกฤษ)" }
    elseif ($Board -match 'CLOUDSCREEN') { $m = "ขั้นต่อไป`n1. เลือก Wi-Fi บนจอ`n2. เปิด batterycloud.battlab.net กด เพิ่มอุปกรณ์ แล้วใส่รหัสที่ขึ้นบนจอ" }
    else { $m = 'ขั้นต่อไป ตั้ง Wi-Fi แล้วเพิ่มอุปกรณ์ที่ batterycloud.battlab.net' }
    [void](Ask "สำเร็จ: $($b.n)`n`n$m`n`nถ้าจอไม่เปิดเอง ให้กดปุ่ม RST หรือถอดสายแล้วเสียบใหม่" 'OK' 'Information'); exit 0
  }
  $r = Ask "ติดตั้งไม่สำเร็จที่ $com`n`n1. ปิดโปรแกรมอื่นที่ใช้พอร์ตนี้ (เช่น หน้าเว็บติดตั้ง หรือ Serial Monitor)`n2. ตรวจว่าเลือกไฟล์ตรงรุ่น: $($b.n)`n3. กดปุ่ม BOOT ค้างไว้ กด RST 1 ครั้ง แล้วปล่อย BOOT`n`nทำแล้วกด Retry" 'RetryCancel' 'Warning'
  if ($r -ne 'Retry') { exit 1 }
}
