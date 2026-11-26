#!/bin/sh
# RISC OS port, copyright David Sharp 2026. GPL-3.0 (see openq4/LICENSE).
# Builds the SDL3 shim smoke test (build/riscos-sdl3shim/hello, ELF) through the .pc files,
# as openQ4's Meson build links. Run in the openq4-riscos image after riscos/sdl3shim/build.sh.
set -e
cd /work
export PKG_CONFIG_LIBDIR=/work/riscos/pkgconfig
O=build/riscos-sdl3shim
arm-riscos-gnueabihf-gcc -O2 -mfpu=neon -mfloat-abi=hard $(pkg-config --cflags sdl3 openal) \
  riscos/sdl3shim/test/hello.c -o $O/hello $(pkg-config --libs openal sdl3) -static
arm-riscos-gnueabihf-nm $O/hello | awk '$2 ~ /[TDBR]/ && $3 ~ /^SDL_/ { print $3 }' | sort | uniq -d > $O/dup.txt
echo "duplicate SDL_ symbols: $(wc -l < $O/dup.txt)"
echo "SDL2_ symbols linked: $(arm-riscos-gnueabihf-nm $O/hello | grep -c ' SDL2_')"
ls -l $O/hello
