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

# CPU a "performance" mientras suena (si la frecuencia sube y baja, el audio se corta); al salir
# se deja como estaba
GOV=/tmp/granubrick_gov
: > "$GOV"
for g in /sys/devices/system/cpu/cpufreq/policy*/scaling_governor; do
  [ -w "$g" ] || continue
  echo "$g $(cat "$g")" >> "$GOV"
  echo performance > "$g" 2>/dev/null
done

./granubrick "$@" > granubrick.log 2>&1

while read -r g v; do echo "$v" > "$g" 2>/dev/null; done < "$GOV"
rm -f "$GOV"

# si GranuBrick se cerró de golpe con una tarjeta quitada a PipeWire, se le devuelve aquí
# (para que EmulationStation vuelva a sonar)
PW=/tmp/granubrick_pw_released
if [ -f "$PW" ]; then
  export LC_ALL=C XDG_RUNTIME_DIR=${XDG_RUNTIME_DIR:-/var/run}
  [ -S /var/run/pulse/native ] && export PULSE_SERVER=${PULSE_SERVER:-unix:/var/run/pulse/native}
  while read -r card prof; do pactl set-card-profile "$card" "$prof" 2>/dev/null; done < "$PW"
  rm -f "$PW"
fi
