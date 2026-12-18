# GRANUBRICK

Granulador y timestretch en tiempo real para la **TrimUI Brick**, con **entrada de audio en vivo**,
3 LFO y los 2 joysticks como fuentes de modulación de cualquier parámetro.
Es una app nativa (C + SDL2) para ARM64. También funciona en cualquier Linux con SDL2.

> ⚠️ **Usa auriculares.** Si entras por el micrófono y sales por el altavoz, se acopla.

## Dos modos

- **LIVE**: graba la entrada todo el tiempo en un búfer de 10,9 s y lanza granos desde un punto
  `RETARDO` por detrás del presente. Con **FREEZE** (A) deja de grabar y sigue granulando lo que tiene.
  `FEEDBACK` devuelve los granos al búfer: nubes que se van acumulando.
- **STRETCH**: un cabezal recorre un **bucle** a `VELOCIDAD` (de −200 % a +200 %) y los granos
  se leen alrededor de él, así que el tiempo y el tono van por separado:
  - 25 % estira la duración 4 veces con el mismo tono;
  - 0 % (o FREEZE) congela un instante;
  - los valores negativos van hacia atrás.

  El bucle se llena de dos formas:
  - **B (ATRAPAR)**: copia los últimos `CAPTURA` segundos de la entrada y entra en STRETCH al instante.
  - **Y (GRABAR)**: empieza a grabar, y al pulsar otra vez para y entra en STRETCH. Hasta 30 s.

## Controles

| botón | acción |
|---|---|
| cruceta ↑ ↓ | elegir parámetro |
| cruceta ← → | cambiar valor (mantener = repetir) |
| L1 / R1 | página: GRANO · FORMA · SCAN · TONO · MEZCLA · LFO 1 · LFO 2 · LFO 3 · SIST. |
| A | FREEZE |
| B | ATRAPAR (últimos `CAPTURA` s → STRETCH) |
| X | LIVE ⇄ STRETCH |
| Y | GRABAR bucle (empezar / parar) |
| **R2** o **SELECT + A** | **MOD**: qué fuentes modulan el parámetro elegido |
| joystick izquierdo / derecho | fuentes de modulación (cada uno da X e Y) |
| L3 / R3 (pulsar el joystick) | devolver ese joystick al centro (útil en modo RETENER) |
| SELECT mantenido | ajuste fino |
| START | valor por defecto del parámetro |
| SELECT + START, o MENU | salir (los ajustes y la modulación se guardan en `granubrick.cfg`) |

## Parámetros

| página | parámetro | qué hace |
|---|---|---|
| GRANO | TAMAÑO | duración de cada grano (5 ms – 1 s) |
| | DENSIDAD | cuántos granos se solapan (0,5 – 16) |
| | IRREGULAR | 0 % = granos a ritmo fijo, 100 % = al azar |
| | DISPERSIÓN | *spread*: cada grano lee en un punto al azar alrededor del cabezal (0 – 1 s) |
| FORMA | ATAQUE | subida de cada grano, en % de su duración (suaviza el inicio) |
| | RELEASE | bajada de cada grano, en % de su duración (si ATAQUE + RELEASE pasan de 100 %, se reparten) |
| | PANEO AZAR | cada grano sale en un punto estéreo al azar (0 = centro, 100 % = todo el estéreo) |
| | REVERSA | probabilidad de que un grano suene al revés |
| SCAN | SCAN | **posición de lectura**: recorre el búfer a mano (o con un LFO / joystick). En STRETCH es el punto dentro del bucle (0–100 %); en LIVE, cuánto atrás (0 % = ahora, 100 % = 9 s) |
| | VELOCIDAD | (STRETCH) el cabezal avanza solo a esta velocidad; 0 % = solo SCAN lo mueve |
| | RETARDO | (LIVE) distancia mínima al presente |
| | CAPTURA | segundos que copia ATRAPAR |
| TONO | TONO | transposición ±24 semitonos (no cambia la duración) |
| | TONO AZAR | variación aleatoria de tono por grano |
| | FILTRO / RESONANCIA | filtro pasa bajos sobre los granos |
| MEZCLA | FEEDBACK | granos de vuelta al búfer (LIVE) |
| | MEZCLA | seco / granos |
| | GANANCIA IN, VOLUMEN | niveles |
| LFO 1 / 2 / 3 | FORMA | seno, triángulo, rampa sube, rampa baja, cuadrada, azar S&H, azar suave |
| | VELOCIDAD | 0,01 – 30 Hz |
| | NIVEL | amplitud de salida (0 – 100 %) |
| | SIMETRÍA | deforma la onda (en la cuadrada es el ancho de pulso) |
| SIST. | ENTRADA | micrófono o interfaz USB, archivos `.wav` de `samples/`, o silencio |
| | JOY IZQ / JOY DER | DIRECTO: al soltar vuelve a 0 · RETENER: se queda donde lo dejaste |
| | SUAVIZADO | suaviza el movimiento de los joysticks (0 – 500 ms) |

## Modulación

Hay **7 fuentes**: LFO 1, LFO 2, LFO 3, JOY IZQ X, JOY IZQ Y, JOY DER X y JOY DER Y. **Cualquier
parámetro** puede recibir cualquier combinación de ellas, cada una con su cantidad (de −100 % a +100 %),
**incluidos los de los propios LFO**. Así un joystick puede cambiar la velocidad, el nivel o la simetría
de un LFO, y un LFO puede modular a otro.

1. Ve al parámetro que quieres modular (por ejemplo SCAN) y pulsa **R2** (o SELECT + A).
2. Se abre la vista MOD de ese parámetro: una fila por fuente, con su valor en vivo (barra azul) y la
   cantidad (barra violeta). ↑ ↓ eligen la fuente, ← → cambian la cantidad (SELECT = de 1 en 1) y
   START la pone a 0.
3. L1 / R1 pasan al destino anterior o siguiente sin salir. R2 o B vuelven.

En la lista, un parámetro modulado lleva `~` junto al nombre, y una marca violeta en su barra muestra
dónde está ahora mismo. La modulación suma en la escala de la barra: +100 % recorre todo el rango, y el
resultado se recorta en los extremos. Para que un LFO barra todo el SCAN, pon SCAN al 50 % y la cantidad
al 50 %.

Ejemplos:
- **Escanear el bucle con la mano**: STRETCH, VELOCIDAD 0 %, SCAN 50 %, JOY DER X → SCAN +50 %.
- **Barrido automático controlado por joystick**: LFO 1 (RAMPA SUBE) → SCAN +50 %, y JOY IZQ Y → LFO 1 VELOCIDAD +40 %.
- **Granos que respiran**: LFO 2 (SENO, 0,1 Hz) → TAMAÑO +30 % y LFO 3 (AZAR SUAVE) → PANEO AZAR +100 %.

## Entrada de audio en la Brick

La app usa la entrada de grabación que ofrece SDL (ALSA por debajo). Para saber qué tiene tu consola,
conéctate por SSH y escribe `arecord -l`, o mira la lista de la página AUDIO → ENTRADA. Los casos posibles:

- **Micrófono o entrada propia**: aparece en la lista y ya está.
- **Interfaz de audio USB-C** (class compliant, con adaptador OTG): funciona si el kernel del
  firmware trae `snd-usb-audio`. Enchúfala antes de abrir la app.
- **Sin entrada**: copia archivos `.wav` en `samples/` y elígelos como ENTRADA. Suenan en bucle
  como si fueran la entrada en vivo, y LIVE y STRETCH funcionan igual con ellos.

`./granubrick --list` muestra las entradas y salidas que ve, y el log queda en `granubrick.log`.
Si notas cortes, sube el búfer: `./granubrick --buffer 512` (por defecto 256 muestras, unos 5 ms).

## Instalación en Knulli

1. Apaga la consola y saca la SD (o entra por red: `\\KNULLI\share` en Windows, `smb://knulli` en Mac/Linux).
2. Copia a la carpeta `roms/ports/` de la SD:
   - `port/GranuBrick.sh`
   - `port/GranuBrick.sh.keys` (MENU/hotkey + START cierra la app)
   - `port/GranuBrick-diagnostico.sh`
   - la carpeta `port/granubrick/` entera
3. En la consola: menú principal → START → *Game settings* → *Update gamelists* (o reinicia).
   Aparecen en **Ports**.
4. Si vas a usar una interfaz USB, enchúfala (con adaptador OTG) **antes** de abrir la app.
5. Abre primero **GranuBrick-diagnostico**: se cierra solo a los pocos segundos y deja
   `roms/ports/granubrick/diagnostico.txt` con las entradas de audio, los mandos y una prueba de
   grabación de 2 s. Si algo falla, mándame ese archivo.

También puedes entrar por SSH (`ssh root@knulli`, contraseña de fábrica `linux`) y lanzar
`/userdata/roms/ports/GranuBrick.sh` para ver los mensajes.

## Instalación en otros firmwares

El binario ya compilado está en [`port/granubrick/granubrick`](port/granubrick/granubrick)
(ARM64, glibc ≥ 2.17, usa la `libSDL2-2.0.so.0` del firmware). Según el firmware:

- **PortMaster, Knulli, CrossMix…**: copia `port/GranuBrick.sh` y la carpeta `port/granubrick/`
  juntos a la carpeta de *Ports* (por ejemplo `Roms/PORTS/`). Si PortMaster está instalado, el
  lanzador usa su mapeo de mandos.
- **Firmware de fábrica de TrimUI (Apps)**: copia `port/granubrick/` a `Apps/GranuBrick/`. Ya trae
  `launch.sh` y `config.json`.

Si los botones no responden y en la pantalla sale "botón sin mapear: N", el firmware no tiene mapeo
de mando para SDL. Apunta los números y escríbelos en `granubrick.cfg`:

```
joy_up 13
joy_down 14
joy_a 1
...
```

Los nombres que acepta son `up down left right l1 r1 a b x y select start menu r2 l3 r3`.
Si los joysticks se mueven al revés o cambiados, también se pueden reasignar sus ejes:
`axis_lx 0`, `axis_ly 1`, `axis_rx 2`, `axis_ry 3` (son los valores por defecto).

## Compilar

```sh
./build.sh          # este ordenador: build/granubrick (con teclado: flechas, Q/W, Z X C V, Esc)
./build.sh brick    # ARM64 para la Brick: build/aarch64/granubrick (hace falta: pip install ziglang)
```

Prueba offline del motor, sin hardware: procesa un WAV como si fuera la entrada en vivo.

```sh
build/render entrada.wav salida.wav 20 grab@6 grab=6 speed=25 size=150 dens=6
build/render entrada.wav salida.wav 14 grab@6 speed=0 scan=50 mod=lfo1:scan:50 lfo1_shape=2 joy=3:0.5
```

`build/render` sin argumentos explica la sintaxis.

## Archivos

- `src/engine.c`: el motor (granos, búferes, filtro). No depende de nada.
- `src/main.c`: audio en vivo, pantalla y botones (SDL2).
- `src/font.h`: fuente de mapa de bits, generada desde DejaVu Sans Mono con `tools/gen_font.py`.
