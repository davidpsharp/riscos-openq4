#!/bin/sh
# Runs a command in the openq4-riscos cross-build image with the repository at /work.
#   docker build --platform linux/amd64 -t openq4-riscos-26 riscos/docker
cd "$(dirname "$0")/.."
exec docker run --rm --platform linux/amd64 ${RISCOS_FPU:+-e RISCOS_FPU=$RISCOS_FPU} ${BUILD:+-e BUILD=$BUILD} -v "$PWD":/work -w /work \
  -v "$PWD/openq4-upstream/content/baseoq4/pak0":/work/openq4/content/baseoq4/pak0:ro \
  -v "$PWD/openq4-upstream/content/baseoq4/pak1":/work/openq4/content/baseoq4/pak1:ro \
  -v "$PWD/openq4-upstream/content/baseoq4/pak2":/work/openq4/content/baseoq4/pak2:ro ${Q4_IMAGE:-openq4-riscos-26} "$@"
