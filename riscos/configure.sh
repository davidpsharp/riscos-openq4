#!/bin/sh
# RISC OS port, copyright David Sharp 2026
# Configures openQ4's Meson build for RISC OS in the openq4-riscos image:
#   riscos/sdk.sh riscos/configure.sh [extra meson options]
set -e
cd /work/openq4
# b_asneeded off: libMesaGPU (the Pi 4 GPU driver, loaded from !MesaLibs) is called by nothing by
# name but must be loaded.
# The window title shows the port's version, "openQ4 <VERSION>" (licensee.h; upstream's
# version, 0.15.0, is in the docs). Rerun this after changing VERSION; release.sh checks.
# Reconfigures in place when the build directory exists (WIPE=1 starts again).
BUILD=${BUILD:-build/meson}
if [ -f /work/$BUILD/build.ninja ] && [ -z "$WIPE" ]; then MODE=--reconfigure; else MODE=--wipe; fi
meson setup $MODE /work/$BUILD --cross-file /work/riscos/cross-riscos.ini \
  -Dbuildtype=release -Duse_pch=false -Db_asneeded=false \
  -Dbuild_renderer_vk=false -Dbuild_renderer_gles=disabled -Dopenxr=disabled -Dlinux_x11=disabled \
  -Dbuild_native_tests=false -Dversion_track=riscos -Dversion_iteration="$(cat /work/VERSION)" "$@"
