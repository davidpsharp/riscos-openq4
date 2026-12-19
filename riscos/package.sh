#!/bin/sh
# RISC OS port, copyright David Sharp 2026
# Makes build/riscos/app/!openQ4 from the Meson build (build/meson/openQ4-client_arm) and
# openQ4's own packs (build/meson/baseoq4), in the openq4-riscos image:
#   riscos/sdk.sh riscos/package.sh
# The unstripped ELF stays in build/meson for ro-run dump --elf.
set -e
cd /work
B=${BUILD:-build/meson}
A=build/riscos/app/!openQ4
rm -rf "$A"
mkdir -p "$A"
cp -r riscos/app/!openQ4/. "$A"/
# a mixed program (Mesa from !MesaLibs), so it stays an ELF file (&E1F), stripped; !SharedLibs runs it
# SDL_x calls must reach shared SDL 2 only from the shim's bridge: one from anywhere else is an
# SDL 3 call that missed sdl3_rename.h and would land in SDL 2's function of the same name.
arm-riscos-gnueabihf-nm -D --undefined-only $B/openQ4-client_arm | awk '$2 ~ /^SDL_/ { print $2 }' | sort -u > $B/sdl2-imports.txt
extra=$(comm -23 $B/sdl2-imports.txt /work/build/riscos-sdl3shim/gen/sdl2-used.txt)
[ -z "$extra" ] || { echo "SDL 2 functions called from outside the shim's bridge (missed sdl3_rename.h?): $extra" >&2; exit 1; }
arm-riscos-gnueabihf-strip -o "$A/openQ4,e1f" $B/openQ4-client_arm
cp "$RISCOS_DEVKIT/riscos/PThrTicker,ffa" "$A/"
cp "$RISCOS_DEVKIT/riscos/!MesaLibs/DAClamp,ffc" "$A/"
# USBJoystick (game pads; Apache-2.0), which !Run loads if !System hasn't 0.26 or later
cp riscos/usbjoystick/USBJoystick,ffa "$A/"
# openQ4's own content: pak0 (menus, HUD, fonts), built by Meson. pak1 (precomputed light grids
# for multiplayer maps and two single-player maps; the engine builds them itself when missing)
# and pak2 (650 MB of loading-screen pictures; the retail ones are used instead) are left out.
mkdir -p "$A/baseoq4"
for f in $B/baseoq4/pak0.pk4 $B/baseoq4/mod.json; do [ -f "$f" ] && cp "$f" "$A/baseoq4/"; done
# the launcher, which !Run uses to fetch id's free Quake 4 demo when there's no game data
sh riscos/launcher/build.sh >/dev/null
cp build/launcher/Launcher,ff8 "$A/"
# the GPL-3 licence text, which the binary is distributed under
cp openq4/LICENSE "$A/LICENSE,fff"
ls -l "$A" "$A/baseoq4"
# openQ4's licensing overview and the licences it names: the Quake 4 SDK EULA, which covers the
# game code linked into the binary, must go with every copy.
cp openq4/LICENSING.md "$A/Licensing,fff"
mkdir -p "$A/Licences"
for f in openq4/LICENSES/*; do b=$(basename "$f"); cp "$f" "$A/Licences/${b%.*},fff"; done
cp riscos/usbjoystick/LICENSE "$A/Licences/USBJoystick,fff"
