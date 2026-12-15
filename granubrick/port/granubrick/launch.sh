#!/bin/sh
# lanzador para la carpeta Apps del firmware de TrimUI (Apps/GranuBrick/launch.sh)
cd "$(dirname "$0")" || exit 1
./granubrick > granubrick.log 2>&1
