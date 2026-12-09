#!/bin/sh
# Compila el módulo de portadas (libnx de git, porque Atmosphère 1.12.x lo necesita más nuevo que la imagen).
cd "$(dirname "$0")"
exec podman run --rm -v "$PWD":/src:Z -w /src docker.io/devkitpro/devkita64 sh -c \
  'make -C lib/libnx/nx -j8 >/dev/null 2>&1 && make -C lib/libnx/nx install >/dev/null 2>&1 && echo libnx ok && make -C lib/ams/libraries/libstratosphere -j8 >/tmp/ls.log 2>&1 || { tail -30 /tmp/ls.log; exit 1; }; echo stratosphere ok && make -j8 "$@"' sh "$@"
