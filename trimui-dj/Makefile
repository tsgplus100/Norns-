# TORNA - compilación
#
#   make            compila para esta máquina (para probar en el PC)
#   make brick      compila para la Trimui Brick (aarch64) con zig
#   make package    arma dist/ listo para copiar a la tarjeta SD

SRC = src/main.c src/audio.c src/ui.c src/library.c src/rekordbox.c src/tempo.c src/decoders.c
CFLAGS ?= -O2 -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare -Wno-missing-field-initializers
SDL_CFLAGS ?= $(shell pkg-config --cflags sdl2)
SDL_LIBS ?= $(shell pkg-config --libs sdl2)

ZIG ?= python3 -m ziglang
SYSROOT = build/sysroot-arm64

all: torna

torna: $(SRC) src/torna.h
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -o $@ $(SRC) $(SDL_LIBS) -lm -lpthread

# la Brick con Knulli trae libSDL2: se enlaza contra ella (no se incluye en el paquete)
brick: build/torna-aarch64

build/torna-aarch64: $(SRC) src/torna.h $(SYSROOT)/.ok
	$(ZIG) cc -target aarch64-linux-gnu.2.28 -O2 -s -Wall \
	  -I$(SYSROOT)/usr/include/SDL2 -I$(SYSROOT)/usr/include/aarch64-linux-gnu -D_REENTRANT \
	  -o $@ $(SRC) -L$(SYSROOT)/lib -lSDL2-2.0 -lm -lpthread -Wl,--allow-shlib-undefined

$(SYSROOT)/.ok: tools/fetch_sdl_arm64.sh
	sh tools/fetch_sdl_arm64.sh $(SYSROOT)
	touch $@

package: build/torna-aarch64
	sh tools/package.sh

build/bpmtest: tools/bpmtest.c src/audio.c src/tempo.c src/decoders.c src/rekordbox.c src/torna.h
	mkdir -p build
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -o $@ tools/bpmtest.c src/audio.c src/tempo.c src/decoders.c src/rekordbox.c $(SDL_LIBS) -lm

build/rbdump: tools/rbdump.c src/rekordbox.c src/torna.h
	mkdir -p build
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -o $@ tools/rbdump.c src/rekordbox.c

clean:
	rm -rf torna build dist

.PHONY: all brick package clean
