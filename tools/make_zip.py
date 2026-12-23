# Ready-to-flash set for customers (Windows, no Python needed): python3 tools/make_zip.py <firmware dir> <version> <out dir>
# esptool.exe is Espressif's own build (GPLv2+, licence and source link inside the zip).
import hashlib, io, shutil, sys, urllib.request, zipfile
from pathlib import Path
R = Path(__file__).resolve().parents[1]; src, ver, out = Path(sys.argv[1]), sys.argv[2], Path(sys.argv[3])
URL = 'https://github.com/espressif/esptool/releases/download/v4.8.1/esptool-v4.8.1-win64.zip'
SHA = '2483d409e241d8826ae0ff023eecf31a7d4de6c10ca5ee855b1420cdfd53aaf6'
C = Path('/tmp/esptool-win64.zip')
if not C.exists(): C.write_bytes(urllib.request.urlopen(URL).read())
assert hashlib.sha256(C.read_bytes()).hexdigest() == SHA, 'esptool download changed'
D = out / f'BATTLAB_v{ver}'; shutil.rmtree(D, ignore_errors=True); (D / 'firmware').mkdir(parents=True); (D / 'tools').mkdir(); (D / 'screens').mkdir()
for f in R.glob('*_WINDOWS.bat'): shutil.copy(f, D)
shutil.copy(R / 'tools/win/flash.ps1', D / 'tools'); shutil.copy(R / 'tools/win/README_TH.txt', D)
for f in list(src.glob('*.bin')) + [src / 'SHA256SUMS.txt']: shutil.copy(f, D / 'firmware')
for n in ('', '_DAY'): shutil.copy(R / f'assets/screens/ALL_SCREENS_CLOUDSCREEN{n}.png', D / 'screens')
z = zipfile.ZipFile(C)
(D / 'tools/esptool.exe').write_bytes(z.read('esptool-win64/esptool.exe')); (D / 'tools/esptool-LICENSE.txt').write_bytes(z.read('esptool-win64/LICENSE'))
(D / 'tools/esptool-SOURCE.txt').write_text('esptool 4.8.1 by Espressif Systems, GPL-2.0-or-later\r\nhttps://github.com/espressif/esptool/tree/v4.8.1\r\n')
p = out / f'BATTLAB_v{ver}_FLASH_NO_PYTHON.zip'
with zipfile.ZipFile(p, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as o:
    for f in sorted(D.rglob('*')):
        if f.is_file(): o.write(f, f.relative_to(out))
print(p, p.stat().st_size)
