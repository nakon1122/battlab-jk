#!/bin/sh
# Tests and renders the service tool on a PC. usage: LGFX=<LovyanGFX 1.1.16> AJ=<ArduinoJson 6> sh tools/sim/run_svc.sh <outdir>
# Needs /tmp/simobj/lib.a, built once by tools/sim/run.sh
set -e
cd "$(dirname "$0")"; mkdir -p "$1"
g++ -std=c++17 -include Arduino.h -O1 -w -DLGFX_LINUX_FB -DBATTLAB_SIM -DBATTLAB_ES3C40 -I. -I../../include -I"$LGFX/src" -I"$AJ/src" ../../test/svc_test.cpp /tmp/simobj/lib.a -lpthread -o /tmp/simobj/svc_test
/tmp/simobj/svc_test "$1"
for B in "-DBATTLAB_ES3C40" ""; do
  g++ -std=c++17 -include Arduino.h -O1 -w -DLGFX_LINUX_FB -DBATTLAB_SIM -DBATTLAB_SERVICE -DBATTLAB_DISPLAY $B -DARDUINOJSON_ENABLE_ARDUINO_STRING=1 -I. -I../../include -I../../src/service -I"$LGFX/src" -I"$AJ/src" ../../test/svc_board_test.cpp /tmp/simobj/lib.a -lpthread -o /tmp/simobj/svc_board
  /tmp/simobj/svc_board 1; /tmp/simobj/svc_board 45; /tmp/simobj/svc_board 260
done
