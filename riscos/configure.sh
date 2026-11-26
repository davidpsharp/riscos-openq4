#!/bin/sh
# RISC OS port, copyright David Sharp 2026
# Configures openQ4's Meson build for RISC OS in the openq4-riscos image:
#   riscos/sdk.sh riscos/configure.sh [extra meson options]
set -e
cd /work/openq4
meson setup --wipe /work/build/meson --cross-file /work/riscos/cross-riscos.ini \
  -Dbuildtype=release -Duse_pch=false \
  -Dbuild_renderer_vk=false -Dbuild_renderer_gles=disabled -Dopenxr=disabled -Dlinux_x11=disabled \
  -Dbuild_native_tests=false "$@"
