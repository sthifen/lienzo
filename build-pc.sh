#!/bin/sh
# Compila Lienzo para la PC (pruebas visuales). Ejecutar desde una carpeta que tenga "sdmc:".
cd "$(dirname "$0")"
mkdir -p build-pc
gcc -O2 -c source/qrcodegen.c -Iinclude -o build-pc/qrcodegen.o || exit 1
g++ -std=gnu++20 -O1 -g -Wall -Wno-unused -DLIENZO_HOST_TEST -Iinclude -Isource -Inxengine/src \
  source/app.cpp source/screens.cpp source/platform.cpp source/render.cpp source/ui.cpp source/icons.cpp \
  source/mock.cpp source/project.cpp source/img.cpp source/theme.cpp source/net.cpp source/server.cpp \
  source/album.cpp source/homelook.cpp tools/install_pc.cpp build-pc/qrcodegen.o \
  $(pkg-config --cflags --libs sdl2 SDL2_ttf) -lGL -lwebp -lz -lpthread -o build-pc/lienzo
