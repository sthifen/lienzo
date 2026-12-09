#!/bin/sh
# Compila Lienzo con la imagen oficial de devkitPro (podman).
cd "$(dirname "$0")"
exec podman run --rm -v "$PWD":/src:Z -w /src docker.io/devkitpro/devkita64 make -j4 "$@"
