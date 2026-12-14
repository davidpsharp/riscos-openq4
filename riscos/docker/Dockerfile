# Cross-build environment for openQ4 on RISC OS 5 (ARMv7, hard float): riscos-doom3's image
# doom3-riscos-28 (riscos-crossdev 1.14: GCCSDK GCC 10.2, UnixLib 5.0.3.12, riscos-mesa 20.3.5-28
# devkit, whose shared Mesa libraries the game is linked against) plus clang 18, which compiles openQ4's C++20 against GCC 10's
# headers and libraries (as the OpenTS port does), and Meson.
#   docker build --platform linux/amd64 -t openq4-riscos-28 riscos/docker
FROM doom3-riscos-28:latest
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        clang-18 lld-18 ninja-build python3 python3-pip pkg-config \
 && pip3 install --break-system-packages 'meson>=1.6' 2>/dev/null || pip3 install 'meson>=1.6' \
 && rm -rf /var/lib/apt/lists/*
WORKDIR /work
