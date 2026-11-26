#!/bin/sh
# RISC OS port, copyright David Sharp 2026
# Links openQ4's game module (its core library and its own idlib) into one relocatable
# object for the static RISC OS executable, then makes every symbol local except the
# module's entry points, so the game's idlib flavour stays private as it is in a DLL.
#   link-game.sh out.o libopenq4_game_core.a libopenq4_game_idlib.a
set -e
out=$1; core=$2; idlib=$3
arm-riscos-gnueabihf-ld -r -o "$out.tmp" -u GetGameAPI --whole-archive "$core" --no-whole-archive "$idlib"
arm-riscos-gnueabihf-objcopy --keep-global-symbol=GetGameAPI \
  --keep-global-symbol=openQ4_Mem_GetModuleStats "$out.tmp" "$out"
rm -f "$out.tmp"
