#!/bin/bash
# GRANUBRICK: lanzador para TrimUI Brick (y otras consolas Linux ARM64).
# va junto a la carpeta granubrick/ (Ports, Roms/PORTS, Apps... según el firmware).
# si PortMaster está instalado, se usa su mapeo de mandos; si no, se lanza tal cual.

DIR="$(cd "$(dirname "$0")" && pwd)"
[ -x "$DIR/granubrick/granubrick" ] && DIR="$DIR/granubrick"

XDG_DATA_HOME=${XDG_DATA_HOME:-$HOME/.local/share}
for c in /opt/system/Tools/PortMaster /opt/tools/PortMaster "$XDG_DATA_HOME/PortMaster" \
         /roms/ports/PortMaster /mnt/SDCARD/Apps/PortMaster/PortMaster /userdata/roms/ports/PortMaster; do
  if [ -f "$c/control.txt" ]; then
    controlfolder="$c"
    # shellcheck disable=SC1091
    source "$controlfolder/control.txt"
    get_controls 2>/dev/null
    break
  fi
done

cd "$DIR" || exit 1
# si el firmware trae su propia libSDL2 en la carpeta del port, también sirve
export LD_LIBRARY_PATH="$DIR/libs:${LD_LIBRARY_PATH:-}"
./granubrick "$@" > granubrick.log 2>&1
