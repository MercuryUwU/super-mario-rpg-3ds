#!/bin/bash
# interpreter-only PC build: host_i.sh OUTBIN
cd "$(dirname "$0")/.."; mkdir -p build; python3 tools/ops65816.py build/interp_gen.h
gcc -D_GNU_SOURCE -O2 -g -w -DPPU_CHECK -Ibuild -Iruntime runtime/{cpu,cpu_sa1,sa1,snes,apu,ppu,font,panel,rpg,main_host}.c ${PANEL:-runtime/panel_none.c} test/no_recomp.c -o $1
