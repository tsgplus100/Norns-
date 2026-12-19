#!/bin/bash
# TORNA - lanzador para Knulli (carpeta Ports)
# copia este archivo y la carpeta "torna" a /userdata/roms/ports/

DIR="$(cd "$(dirname "$0")" && pwd)/torna"
cd "$DIR" || exit 1
export TORNA_HOME="$DIR"

# interfaces USB multicanal: con PipeWire, el perfil "pro-audio" expone todos
# los canales (si no, solo se ven 2). crea el archivo "sin-pro-audio" en la
# carpeta torna para que el lanzador no toque los perfiles.
if [ ! -f "$DIR/sin-pro-audio" ] && command -v pactl >/dev/null 2>&1; then
  pactl list cards short 2>/dev/null | awk '{print $2}' | grep -i usb | while read -r card; do
    pactl set-card-profile "$card" pro-audio 2>/dev/null
  done
  sleep 0.3
fi

# si el audio falla con PipeWire, prueba ALSA directo quitando el "#":
#export SDL_AUDIODRIVER=alsa

./torna-aarch64 > "$DIR/torna.log" 2>&1
