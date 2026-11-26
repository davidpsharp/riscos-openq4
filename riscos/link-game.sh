#!/bin/sh
# RISC OS port, copyright David Sharp 2026
# Makes openQ4's game module (its core library and its own idlib) linkable into the static
# RISC OS executable: every symbol the game defines, except its entry point GetGameAPI, is
# renamed g4_<name> in both libraries (definitions and references alike), so the game's idlib
# flavour stays private as it is in a DLL. The result is one archive, linked whole.
# (An "ld -r" object with the other symbols made local trips binutils 2.30: ldlang.c 6635.)
#   link-game.sh out.a libopenq4_game_core.a libopenq4_game_idlib.a
set -e
out=$1; core=$2; idlib=$3
work=$out.d
rm -rf "$work"; mkdir -p "$work/core" "$work/idlib"
arm-riscos-gnueabihf-nm -g --defined-only "$core" "$idlib" 2>/dev/null |
  awk 'NF == 3 && $2 != "U" { print $3 }' | grep -v '^GetGameAPI$' | sort -u |
  awk '{ print $1 " g4_" $1 }' > "$work/rename.txt"
# Meson's archives are thin: their members are paths to the objects, copied here.
n=0
for o in $(arm-riscos-gnueabihf-ar t "$core"); do n=$((n+1)); cp "$o" "$work/core/c$n.o"; done
for o in $(arm-riscos-gnueabihf-ar t "$idlib"); do n=$((n+1)); cp "$o" "$work/idlib/i$n.o"; done
for o in "$work"/core/*.o "$work"/idlib/*.o; do
  arm-riscos-gnueabihf-objcopy --redefine-syms="$work/rename.txt" "$o"
done
rm -f "$out"
arm-riscos-gnueabihf-ar rcs "$out" "$work"/core/*.o "$work"/idlib/*.o
rm -rf "$work"
