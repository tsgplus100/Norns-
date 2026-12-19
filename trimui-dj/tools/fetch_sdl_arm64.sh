#!/bin/sh
# baja las cabeceras y la librería SDL2 de aarch64 (Ubuntu ports) solo para
# ENLAZAR. en la Brick se usa la libSDL2 que ya trae Knulli.
set -e
DEST=${1:-build/sysroot-arm64}
BASE=https://ports.ubuntu.com/ubuntu-ports/pool
VER=2.30.0+dfsg-1ubuntu3.1
mkdir -p "$DEST/debs" "$DEST/lib"
for p in main/libs/libsdl2/libsdl2-2.0-0_${VER}_arm64.deb universe/libs/libsdl2/libsdl2-dev_${VER}_arm64.deb; do
  f="$DEST/debs/$(basename "$p")"
  [ -f "$f" ] || curl -sSfL -o "$f" "$BASE/$p"
  dpkg-deb -x "$f" "$DEST"
done
cp "$DEST"/usr/lib/aarch64-linux-gnu/libSDL2-2.0.so.0.* "$DEST/lib/"
ln -sf "$(basename "$DEST"/lib/libSDL2-2.0.so.0.*)" "$DEST/lib/libSDL2-2.0.so"
echo "SDL2 arm64 listo en $DEST"
