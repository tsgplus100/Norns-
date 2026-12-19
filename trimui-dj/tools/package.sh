#!/bin/sh
# arma dist/ con la misma estructura que /userdata/roms/ports/ en Knulli
set -e
rm -rf dist
mkdir -p dist/ports/torna
cp build/torna-aarch64 dist/ports/torna/
cp tools/Torna.sh dist/ports/Torna.sh
chmod +x dist/ports/Torna.sh dist/ports/torna/torna-aarch64
cp README.md dist/ports/torna/LEEME.md
(cd dist && zip -qr torna-knulli.zip ports)
echo "listo: dist/torna-knulli.zip"
