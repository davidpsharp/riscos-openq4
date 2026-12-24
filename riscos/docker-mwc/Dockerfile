# RISC OS port, copyright David Sharp 2026
# Cross-build environment for openQ4 with MWC (Andy Youll's MultiWorkerCores): riscos-crossdev 1.19
# (GCC 10.2, UnixLib 5.0.3.17, whose pthreads can run on a Pi's other cores) with riscos-mesa's
# 20.3.5-28 devkit in place of the one it carries (as riscos-doom3's image), plus clang 18 and Meson
# as riscos/docker.
#   docker build --platform linux/amd64 -t openq4-riscos-mwc riscos/docker-mwc
#   Q4_IMAGE=openq4-riscos-mwc BUILD=build/meson-mwc riscos/sdk.sh riscos/configure.sh
FROM ghcr.io/adyoull/riscos-crossdev:1.19
ARG MESA_DEVKIT=20.3.5-28
ARG MESA_DEVKIT_SHA256=d659c4e99b91d1c6ea5da1ef51eaa7e625e965c08be9b52597eba79912b37591
RUN curl -fsSL -o /tmp/devkit.tgz \
      https://github.com/adyoull/riscos-mesa/releases/download/v$MESA_DEVKIT/riscos-mesa-devkit-$MESA_DEVKIT.tgz \
 && echo "$MESA_DEVKIT_SHA256  /tmp/devkit.tgz" | sha256sum -c - \
 && rm -rf /opt/riscos-crossdev/devkit/env \
 && mkdir /opt/riscos-crossdev/devkit/env \
 && tar xzf /tmp/devkit.tgz -C /opt/riscos-crossdev/devkit/env --strip-components=1 \
 && rm /tmp/devkit.tgz \
 && grep -q "$MESA_DEVKIT" /opt/riscos-crossdev/devkit/env/VERSION \
 && test -f /opt/riscos-crossdev/devkit/env/lib/libMesaGPU.a
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        clang-18 lld-18 ninja-build python3 python3-pip pkg-config \
 && pip3 install --break-system-packages 'meson>=1.6' 2>/dev/null || pip3 install 'meson>=1.6' \
 && rm -rf /var/lib/apt/lists/*
WORKDIR /work
