#!/bin/bash
# GRANUBRICK: diagnóstico. ejecútalo desde el menú Ports de Knulli.
# guarda todo en granubrick/diagnostico.txt (en la SD: roms/ports/granubrick/diagnostico.txt)
DIR="$(cd "$(dirname "$0")" && pwd)/granubrick"
OUT="$DIR/diagnostico.txt"
{
  echo "=== GRANUBRICK diagnóstico $(date)"
  echo; echo "=== sistema"; uname -a; cat /etc/os-release 2>/dev/null | head -3
  cat /usr/share/batocera/batocera.version 2>/dev/null
  ldd --version 2>&1 | head -1
  echo; echo "=== tarjetas de sonido"; cat /proc/asound/cards 2>&1
  echo; echo "=== canales USB (/proc/asound/card*/stream*)"; for f in /proc/asound/card*/stream*; do echo "-- $f"; cat "$f"; done 2>&1
  echo; echo "=== dispositivos de grabación (arecord -l)"; arecord -l 2>&1
  echo; echo "=== dispositivos de reproducción (aplay -l)"; aplay -l 2>&1
  echo; echo "=== PipeWire / Pulse (fuentes)"
  (pactl list short sources; pactl list short sinks; wpctl status) 2>&1 | head -80
  echo; echo "=== tarjetas en PipeWire (perfil activo)"
  (export LC_ALL=C XDG_RUNTIME_DIR=${XDG_RUNTIME_DIR:-/var/run}; [ -S /var/run/pulse/native ] && export PULSE_SERVER=unix:/var/run/pulse/native
   pactl list cards | grep -E "Card #|Name:|alsa.card =|Active Profile") 2>&1 | head -40
  echo; echo "=== mixer de cada tarjeta (amixer)"
  for c in /proc/asound/card[0-9]*; do n=${c##*card}; echo "-- tarjeta $n: $(cat $c/id 2>/dev/null)"; amixer -c "$n" scontents 2>&1 | head -60; done
  echo; echo "=== USB"; lsusb 2>&1
  echo; echo "=== módulo snd-usb-audio"
  (lsmod | grep -i snd_usb) 2>&1; ls /lib/modules/*/kernel/sound/usb 2>&1 | head
  echo; echo "=== mandos"; grep -E "^N:|^H:" /proc/bus/input/devices 2>&1
  echo; echo "=== SDL2"; ls -la /usr/lib/libSDL2* /usr/lib64/libSDL2* 2>&1
  echo "SDL_GAMECONTROLLERCONFIG=${SDL_GAMECONTROLLERCONFIG:-(vacío)}" | cut -c1-300
  echo; echo "=== granubrick.log (la última vez que se abrió GranuBrick)"; tail -60 "$DIR/granubrick.log" 2>&1
  echo; echo "=== granubrick.cfg (audio)"; grep -E "^(audio|salida|source|canales|forzar|capa)" "$DIR/granubrick.cfg" 2>&1
  echo; echo "=== granubrick --list"
  cd "$DIR" && ./granubrick --list 2>&1
  echo; echo "=== prueba de salida: pitidos en cada tarjeta (440 Hz = canales 1+2, 880 = 3+4, 1320 = 5+6...)"
  cd "$DIR" && ./granubrick --probar-salida 2>&1
  echo; echo "=== prueba de grabación de 2 s (arecord)"
  arecord -d 2 -f S16_LE -r 48000 -c 2 /tmp/gb_test.wav 2>&1 && ls -la /tmp/gb_test.wav
} > "$OUT" 2>&1
sync
