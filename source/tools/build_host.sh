#!/bin/bash
# PC test build with the recompiled code: build_host.sh ROM RCDIR OUTBIN [entries ...]
set -e
cd "$(dirname "$0")/.."; ROM=$1 RC=$2 OUT=$3; shift 3
mkdir -p build $RC; rm -f $RC/*.o; python3 tools/ops65816.py build/interp_gen.h
python3 tools/recomp.py "$ROM" $RC "$@"
CF="-D_GNU_SOURCE -O1 -w -DPPU_CHECK -Ibuild -Iruntime"
PN=${PANEL:-runtime/panel_none.c}                           # PANEL=games/<g>/panel.c draws that game's pages (-panel)
gcc $CF -c $PN -o $RC/game_panel.o
ls $RC/[rs]c_*.c runtime/{cpu,cpu_sa1,sa1,snes,apu,ppu,font,panel,rpg,main_host}.c | xargs -P 4 -I{} sh -c "gcc $CF -c {} -o $RC/\$(basename {} .c).o"
gcc $RC/*.o -o $OUT
