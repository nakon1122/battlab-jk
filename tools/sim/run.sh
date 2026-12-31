#!/bin/sh
# usage: run.sh script.txt outdir   |   SAN=1 run.sh jsonlist.txt outdir steps seed (random taps)   (needs LGFX=<LovyanGFX 1.1.16> AJ=<ArduinoJson 6.21.5>)
cd "$(dirname "$0")" && mkdir -p "$2" /tmp/simobj
grep -q BATTLAB_SIM $LGFX/src/lgfx/v1/LGFXBase.hpp || sed -i "703s/defined (ARDUINO)/defined (ARDUINO) || defined (BATTLAB_SIM)/" $LGFX/src/lgfx/v1/LGFXBase.hpp # text functions that take a String
F="-O1 -g -w -DLGFX_LINUX_FB -DBATTLAB_SIM -DBATTLAB_VIEWER ${ES:+-DBATTLAB_ES3C40 -DBATTLAB_TOUCH_CAPACITIVE} -DARDUINOJSON_ENABLE_ARDUINO_STRING=1 -DARDUINOJSON_USE_DOUBLE=0 -I. -I../../include -I$LGFX/src -I$AJ/src"
CX="-std=c++17 -include Arduino.h"
if [ ! -f /tmp/simobj/lib.a ]; then for f in $LGFX/src/lgfx/v1/*.cpp $LGFX/src/lgfx/v1/misc/*.cpp $LGFX/src/lgfx/v1/panel/Panel_Device.cpp $LGFX/src/lgfx/v1/platforms/framebuffer/*.cpp $LGFX/src/lgfx/v1/lgfx_fonts.cpp $LGFX/src/lgfx/utility/*.c $(find $LGFX/src/lgfx/Fonts -name "*.c"); do o=/tmp/simobj/$(basename $f).o; case $f in *.c) gcc -std=gnu17 -O1 -w -c $f -o $o;; *) g++ $CX $F -c $f -o $o;; esac || echo "skip $f"; done; ar rcs /tmp/simobj/lib.a /tmp/simobj/*.o; fi
g++ $CX $F ${SAN:+-fsanitize=address,undefined} sim.cpp /tmp/simobj/lib.a -lpthread -o /tmp/simobj/sim${ES} && /tmp/simobj/sim${ES} "$@"
