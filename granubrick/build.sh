#!/bin/bash
# compila GRANUBRICK.
#   ./build.sh          -> build/granubrick (este ordenador, necesita libsdl2-dev)
#   ./build.sh brick    -> build/aarch64/granubrick (TrimUI Brick, ARM64, glibc >= 2.17)
# para ARM64 hace falta zig (pip install ziglang) y las cabeceras de SDL2 (libsdl2-dev).
# no se enlaza contra una libSDL2 de ARM64: se crea una libSDL2 "vacía" solo con los
# nombres de las funciones, y en la consola se usa la libSDL2-2.0.so.0 que ya trae el firmware.
set -euo pipefail
cd "$(dirname "$0")"
CFLAGS="-O2 -Wall -Wextra -Wno-format-truncation -Wno-unused-result"
SDL_INC=$(sdl2-config --cflags)
mkdir -p build

if [ "${1:-}" != "brick" ]; then
  gcc $CFLAGS $SDL_INC -o build/granubrick src/main.c src/engine.c src/fx.c $(sdl2-config --libs) -lm -ldl
  gcc $CFLAGS -o build/render tools/render.c src/engine.c src/fx.c -lm
  echo "listo: build/granubrick build/render"
  exit 0
fi

if command -v zig >/dev/null; then ZIG=(zig); else ZIG=(python3 -m ziglang); fi
TARGET=aarch64-linux-gnu.2.17
OUT=build/aarch64
mkdir -p "$OUT/stub" "$OUT/inc/SDL2"
# Debian/Ubuntu guardan la configuración de SDL en una carpeta por arquitectura (x86):
# para ARM64 basta una mínima, sin las cabeceras de instrucciones de x86
cat > "$OUT/inc/SDL2/_real_SDL_config.h" <<'H'
#define SIZEOF_VOIDP 8
#define HAVE_LIBC 1
#define STDC_HEADERS 1
#define HAVE_STDARG_H 1
#define HAVE_STDDEF_H 1
#define HAVE_STDINT_H 1
#define HAVE_STDIO_H 1
#define HAVE_STDLIB_H 1
#define HAVE_STRING_H 1
#define HAVE_INTTYPES_H 1
#define HAVE_MATH_H 1
#define HAVE_FLOAT_H 1
#define HAVE_LIMITS_H 1
#define HAVE_ALLOCA_H 1
H
SDL_INC="$SDL_INC -I$OUT/inc"
# funciones de SDL que usa main.c -> biblioteca vacía con el mismo soname
gcc $SDL_INC -c -o "$OUT/stub/main.o" src/main.c
nm -u "$OUT/stub/main.o" | awk '{print $2}' | grep '^SDL_' | sort -u |
  awk '{print "void " $1 "(void) {}"}' > "$OUT/stub/sdl_stub.c"
"${ZIG[@]}" cc -target $TARGET -shared -fPIC -Wl,-soname,libSDL2-2.0.so.0 \
  -o "$OUT/stub/libSDL2-2.0.so.0" "$OUT/stub/sdl_stub.c"
ln -sf libSDL2-2.0.so.0 "$OUT/stub/libSDL2.so"
"${ZIG[@]}" cc -target $TARGET -mcpu=cortex_a53 $CFLAGS $SDL_INC -D_REENTRANT \
  -s -o "$OUT/granubrick" src/main.c src/engine.c src/fx.c -L"$OUT/stub" -lSDL2 -lm -lpthread -ldl
"${ZIG[@]}" cc -target $TARGET -mcpu=cortex_a53 $CFLAGS -o "$OUT/render" tools/render.c src/engine.c src/fx.c -lm
echo "listo: $OUT/granubrick"
