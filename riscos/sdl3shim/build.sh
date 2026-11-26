#!/bin/sh
# RISC OS port, copyright David Sharp 2026. GPL-3.0 (see openq4/LICENSE).
# Builds the SDL3 shim (libSDL3.a: SDL 3's API on riscos-mesa's SDL 2) and stages it with
# SDL 3.4.18's headers. Run inside the openq4-riscos image, after riscos/sdl2/build.sh:
#   riscos/sdk.sh riscos/sdl3shim/build.sh
# Output: build/riscos-sdl3shim/stage/{lib,include}; riscos/pkgconfig/sdl3.pc points there.
set -e
cd /work
H=riscos/sdl3shim
O=build/riscos-sdl3shim
STAGE=$O/stage
[ -f $O/lib/libSDL2r.a ] && [ build/riscos-sdl2/stage/lib/libSDL2.a -ot $O/lib/libSDL2r.a ] || $H/rename-sdl2.sh
mkdir -p $O/obj $STAGE/lib $STAGE/include
CC=arm-riscos-gnueabihf-gcc
CFLAGS="-O2 -g -std=gnu11 -Wall -Wno-misleading-indentation -mfpu=neon -mfloat-abi=hard -mtune=cortex-a72 -fstack-clash-protection"
# The SDL 3 side sees only SDL 3's headers; the SDL 2 side only SDL 2's, renamed.
$CC $CFLAGS -I$H/include -I$H -c $H/shim.c -o $O/obj/shim.o
$CC $CFLAGS -include $O/gen/sdl2_rename.h -Ibuild/riscos-sdl2/stage/include/SDL2 -I$RISCOS_DEVKIT/include -I$H \
  -c $H/bridge.c -o $O/obj/bridge.o
rm -f $STAGE/lib/libSDL3.a
arm-riscos-gnueabihf-ar rcs $STAGE/lib/libSDL3.a $O/obj/shim.o $O/obj/bridge.o
cp $O/lib/libSDL2r.a $O/lib/libopenalr.a $STAGE/lib/
rm -rf $STAGE/include/SDL3
cp -R $H/include/SDL3 $STAGE/include/
ls -l $STAGE/lib
