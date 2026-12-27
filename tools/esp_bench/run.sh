#!/bin/sh
# Times every page of the service tool on an emulated ESP32-S3 (instructions at 240 MHz; a real board is slower).
# usage: ESP=<dir with xtensa-esp-elf/ and qemu/ from Espressif's GitHub releases> LGFX=<LovyanGFX 1.1.16> sh tools/esp_bench/run.sh
#   crosstool-NG esp-13.2.0_20240530 (xtensa-esp-elf), qemu esp-develop-9.0.0-20240606 (xtensa-softmmu; needs libslirp0)
D=$(cd "$(dirname "$0")" && pwd); R=$D/../..; O=/tmp/esp_bench; mkdir -p $O; cd $O; L=$LGFX/src; G=$ESP/xtensa-esp-elf/bin/xtensa-esp32s3-elf-g++
F="-Os -w -std=gnu++17 -mlongcalls -ffunction-sections -fdata-sections -fno-exceptions -fno-rtti -fno-threadsafe-statics -D__linux__ -DLGFX_LINUX_FB -DLGFX_USE_V1 -DS3 -I$D/inc -I$D -I$L -I$R/include -I$R/src/service"
[ -f lib.ok ] || { for f in $L/lgfx/v1/LGFXBase.cpp $L/lgfx/v1/LGFX_Sprite.cpp $L/lgfx/v1/lgfx_fonts.cpp $L/lgfx/v1/misc/*.cpp $L/lgfx/v1/panel/Panel_Device.cpp; do $G $F -c $f -o $(basename $f).o || exit 1; done; touch lib.ok; }
$G $F -DSVC_UI="\"$R/src/service/svc_ui.h\"" -c $D/bench.cpp -o bench.o || exit 1
$G bench.o *.cpp.o -Wl,--gc-sections -specs=sim.elf.specs -Wl,--defsym=entire_dram_seg=1 -lm -o bench.elf || exit 1
rm -f u.txt; $ESP/qemu/bin/qemu-system-xtensa -M esp32s3 -display none -serial file:u.txt -monitor none -semihosting -icount shift=0 -kernel bench.elf </dev/null >/dev/null 2>&1 & P=$!
i=0; while [ $i -lt 240 ] && ! grep -q END u.txt 2>/dev/null; do sleep 1; i=$((i+1)); done; kill $P; sh $D/show.sh u.txt
