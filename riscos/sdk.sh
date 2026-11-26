#!/bin/sh
# Runs a command in the openq4-riscos cross-build image with the repository at /work.
#   docker build --platform linux/amd64 -t openq4-riscos riscos/docker
cd "$(dirname "$0")/.."
exec docker run --rm --platform linux/amd64 -v "$PWD":/work -w /work ${Q4_IMAGE:-openq4-riscos} "$@"
