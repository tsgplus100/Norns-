# GRANUBRICK

Granulador y timestretch en tiempo real para la **TrimUI Brick**, con **entrada de audio en vivo**,
efectos (delay, reverb, imagen estéreo, motion), 3 LFO, y los 2 joysticks y los botones L/R como
fuentes de modulación de cualquier parámetro.

> ⚠️ **Usa auriculares.** Si entras por el micrófono y sales por el altavoz, se acopla.

## Dos modos

- **LIVE**: graba la entrada todo el tiempo en un búfer de 10,9 s y lanza granos desde un punto del
  pasado (`RETARDO` + `SCAN`). **FREEZE** es un freno en %: el cabezal de lectura se queda atrás del presente (50 % = avanza a
  media velocidad); al 100 % deja de grabar y sigue granulando lo que tiene. Al soltar el freno
  (0 %), el cabezal vuelve al presente a doble velocidad.
- **STRETCH**: un cabezal recorre un **bucle** a `VELOCIDAD` (de −200 % a +200 %) y los granos se leen
  alrededor de él, así que el tiempo y el tono van por separado:
  - 25 % estira la duración 4 veces con el mismo tono;
  - 0 % congela un instante;
  - los valores negativos van hacia atrás.

  El bucle se llena de dos formas:
  - **ATRAPAR** (sin botón por defecto: asígnalo en BOTONES): copia los últimos `CAPTURA` segundos de la entrada y pasa a STRETCH.
  - **Y (GRABAR BUCLE)**: graba hasta que vuelves a pulsar, como mucho 30 s.

  El modo se cambia en la pestaña **SCAN** (perilla MODO) o con el botón que asignes a
  MODO LIVE/STRETCH en la página BOTONES. Ningún botón cambia de modo por defecto.

## Controles

| botón | acción |
|---|---|
| cruceta ↑ ↓ | elegir parámetro (en las páginas de perillas, pasa a la siguiente perilla) |
| cruceta ← → | cambiar valor (mantener = repetir; con SELECT, ajuste fino) |
| **L2 / R2** | página anterior / siguiente (también SELECT + ↑ / ↓) |
| **L1 / R1** (índices) | **botones de modulación**: fuentes BOTÓN L / R |
| A \* | FREEZE 100 % / vuelve al % que tenía |
| B \* | VOLVER (de INFO y de la matriz) |
| **X** \* | **INFO**: los 3 slots de modulación del parámetro elegido |
| Y \* | GRABAR bucle (empezar / parar) |
| SELECT + INFO | MATRIZ: todos los ruteos |
| SELECT + GRABAR | grabar la salida a WAV (empezar / parar) |
| START (pulsar y soltar) | valor por defecto del parámetro (en INFO: quitar el ruteo) |
| joysticks | fuentes de modulación (X e Y de cada uno) |
| **START mantenido + joystick izq.** (o el botón elegido en BOTONES) | **2.ª capa**: el stick izquierdo mueve JOY IZQ X 2 / Y 2; al soltar START se quedan fijas ahí |
| **SELECT mantenido + joystick der.** (o el botón elegido en BOTONES) | **2.ª capa** del stick derecho: JOY DER X 2 / Y 2, igual |
| **L3 / R3** (pulsar el joystick) | **botones de modulación**: fuentes CLIC L3 / R3, momentáneas o HOLD (como L y R) |
| SELECT + L3 / R3 | devolver ese joystick al centro, y su 2.ª capa (para el modo RETENER) |
| SELECT + START, o MENU | salir; los ajustes y la modulación se guardan en `granubrick.cfg` |

\* **Botones asignables (página BOTONES).** A, B, X, Y son solo los valores por defecto. En la
página **BOTONES** cada acción tiene su botón: FREEZE, INFO, VOLVER, GRABAR BUCLE,
**ATRAPAR > STRETCH**, **MODO LIVE/STRETCH** y GRABAR SALIDA. Elige la fila, **→** y pulsa el botón
(sirven A B X Y, L1/R1, L3/R3, los dos botones de debajo de la pantalla, teclas…). **←** vuelve al
botón por defecto; otra vez **←** la deja sin botón. Un botón hace una sola cosa: si lo asignas a
otra acción, deja la anterior. ATRAPAR y MODO vienen sin botón. La línea de ayuda de abajo muestra
siempre los botones actuales. A/B/X/Y son los **impresos en la Brick** (como en Knulli: A a la
derecha, B abajo, X arriba, Y a la izquierda). Si tu mando los nombra por posición (estilo Xbox),
pon `export GB_SWAP_AB=0` en `GranuBrick.sh`.

**¿Otros botones para la 2.ª capa?** (por ejemplo los dos que hay justo debajo de la pantalla):
página **CAPAS** → CAPA 2 STICK IZQ / DER → **→** y pulsa el botón que quieras. **←** vuelve a
START / SELECT. Ese botón deja de hacer lo que hacía antes dentro de la app.

Mientras usas la 2.ª capa, la capa normal de ese stick se queda donde estaba; en la cabecera, el
punto morado de cada recuadro es la 2.ª capa. Si START se pulsa y se suelta sin mover el stick, sigue
siendo "valor por defecto".

Si prefieres las páginas en L1/R1 y los botones de modulación en L2/R2, cámbialo en **SIST. → PÁGINAS CON**.

## Pestañas y parámetros

Las pestañas de parámetros son **perillas** (como en la Blackbox): hasta 10 por pantalla. ↑ ↓ pasa
de perilla, ← → cambia el valor. Abajo se lee el nombre completo y el valor de la perilla elegida;
el punto morado en el borde de una perilla es su valor modulado en este momento.

| pestaña | parámetros |
|---|---|
| **GRANO** | TAMAÑO (5 ms – 1 s) · TAMAÑO AZAR (cada grano de ¼× a 4×) · DENSIDAD (granos solapados) · IRREGULAR (0 % = ritmo fijo) · PROB. GRANO (los demás se saltan: texturas con huecos) · ATAQUE · RELEASE (en % del grano) · CURVA (−100 % = subida rápida y blanda, 0 = coseno, +100 % = lenta y percusiva) · REVERSA |
| **SCAN** | SCAN (dónde leen los granos: en STRETCH dentro del bucle, en LIVE de 0 = ahora a 100 % = 9 s atrás) · VENTANA (el cabezal da vueltas solo dentro de este trozo del bucle, desde SCAN) · DISPERSIÓN (*spread*) · TRANSITORIOS (probabilidad de que un grano empiece justo en un ataque del audio) · RETARDO (LIVE) · MODO (LIVE / STRETCH) · VELOCIDAD · FREEZE (freno 0–100 %: 100 % = cabezal detenido) · INERCIA (la velocidad cambia como una cinta, hasta 3 s) · CAPTURA |
| **TONO** | TONO (transposición) · ESCALA · PROB. TONO · RANGO · GLISSANDO · DERIVA · TONO X DIST. · DESAFINACIÓN · TONO LIBRE (ver abajo) |
| **COLOR** | FILTRO GRANO (probabilidad de que un grano pase por un paso banda propio) · RESON. GRANO · CRUSH (probabilidad de bits y muestreo bajos) · CRUSH INTENS. · SATURACIÓN · **DRY/WET** · FEEDBACK (LIVE) · CORTE · RESONANCIA (filtro paso bajos general) |
| **ROBOT** | ROBOT (mezcla) · TONO ROBOT (30 – 800 Hz: la voz queda con esa altura fija, como un vocoder de robot) · CAOS (de robot limpio a susurro/ruido) · FORMANTE (±12 st: voz más grande o más chica sin cambiar la nota) · ANILLO (mezcla del modulador en anillo) · ANILLO HZ (1 – 3000 Hz: de trémolo a metálico) · DIEZMAR (baja la frecuencia de muestreo: digital, sucio) · POSICIÓN FX (ver abajo) |
| **ESPECTRAL** | ESPECTRAL (mezcla) · CONGELAR (sostiene el espectro: 100 % = nota infinita) · DIFUMINAR (los armónicos se esparcen en el tiempo: niebla) · DESPLAZAR (±2000 Hz: mueve todas las frecuencias por igual, suena inarmónico/metálico) · ESTIRAR (escala el espectro: −100 % = la mitad, +100 % = el doble) · LIMPIAR (quita lo débil: deja solo los parciales fuertes, o "agua" digital) · INCLINAR (±12 dB/oct: más oscuro o más brillante) |
| **RESONADOR** | RESONADOR (mezcla) · NOTA (30 – 2000 Hz) · ACORDE (unísono, octavas, quintas, mayor, menor, sus4, séptima, cluster, armónicos) · FEEDBACK (±99 %: el retardo cortito que se vuelve tono; negativo = sólo armónicos impares, más hueco/clarinete) · AMORTIG. (brillo de la resonancia) · ABRIR (desafina las voces, 0 – 50 cents) · EXCITAR (satura lo que entra al resonador) |
| **ESTÉREO** | PANEO AZAR · PANEO ALTERNO · ANCHO (0 = mono, 100 % = original, 200 % = muy ancho) · ROTACIÓN · GRAVES MONO · TRAYECTORIA (MOTION: péndulo, círculo, ocho, espiral, azar) · VELOCIDAD · PROFUNDIDAD · DELANTE/ATRÁS |
| **DLY+REV** | DELAY: TIEMPO (10 ms – 2 s) · FEEDBACK · TONO · PING-PONG · NIVEL — REVERB: MEZCLA · DECAY (0,3 – 30 s) · AMORTIG. · CONGELAR · MODULACIÓN |
| **LFO 1+2**, **LFO3+MRF** | cada LFO: FORMA (seno, triángulo, rampas, cuadrada, azar S&H, azar suave) · VELOCIDAD (0,01 – 30 Hz) · NIVEL · SIMETRÍA · REINICIO; arriba el primero, abajo el segundo. En LFO3+MRF, abajo: MEMORIA A · MEMORIA B · MORPH A>B |
| **MEMORIA** | elegir 1–8 · CARGAR · GUARDAR |
| **ENTRADA** | ENTRADA (micrófono, interfaz USB, archivos `.wav` de `samples/`) · GANANCIA IN · PUERTA · VOLUMEN · GRABAR SALIDA |
| **AUDIO** | SISTEMA (pulseaudio, pipewire, alsa…) · ENTRADA · CANALES ENTRADA (1+2, 3+4… o un canal suelto en mono) · SALIDA (dispositivo) · CANALES SALIDA |
| **BOTONES** | qué botón hace cada acción (ver arriba) |
| **CAPAS** | botón de la 2.ª capa de cada joystick |
| **SIST.** | JOY IZQ / DER (DIRECTO: al soltar vuelve a 0; RETENER: se queda) · SUAVIZ. JOY · RAMPA BOTONES · PÁGINAS CON |

Los parámetros en gris no hacen nada en el modo actual: por ejemplo, VELOCIDAD en LIVE.

**POSICIÓN FX** (en ROBOT) dice dónde van ROBOT, ESPECTRAL y RESONADOR: GRANOS (procesan los
granos, antes de DRY/WET), ENTRADA (procesan lo que entra, antes de granular: los granos toman
la voz ya robotizada) o SALIDA (todo, después del delay y la reverb). Los tres efectos son
independientes y todos sus parámetros se pueden modular con LFO, joysticks y botones. Con las
mezclas a 0 % no gastan CPU.

Ideas:
- **Voz robot clásica**: ROBOT 100 %, TONO ROBOT 110 Hz; rutea JOY DER Y → TONO ROBOT para cantar.
- **Robot que se desarma**: LFO lento → CAOS y → FORMANTE.
- **Resonador de cuerdas**: RESONADOR 70 %, ACORDE MENOR, FEEDBACK 92 %, JOY IZQ X → NOTA.
- **Voz de tubo / clarinete**: FEEDBACK −90 %, AMORTIG. 3 kHz.
- **Nube espectral**: ESPECTRAL 100 %, DIFUMINAR 70 %, CONGELAR mapeado a BOTÓN L HOLD.
- **Metal**: DESPLAZAR +350 Hz con ANILLO 40 %.

## Tono sin que suene a escala

El tono por escala suena obvio cuando todos los granos saltan a notas claras. Aquí la escala es una
**capa de fondo**:

- **PROB. TONO**: solo ese porcentaje de granos se transpone; el resto queda en su tono.
  Con un 10–20 % se oye un brillo armónico, no notas.
- **ESCALA**: OCTAVAS · QUINTAS · **ARMÓNICOS** (serie armónica 2, 3, 4, 5… suena a resonancia
  del propio sonido) · SUBARMÓNICOS · PENTATÓNICA · MAYOR · MENOR · DÓRICA · TONOS ENTEROS · PROPIA.
  La propia se escribe en `granubrick.cfg`, por ejemplo `escala 0 3 7 10`.
- **RANGO**: hasta dónde llegan los saltos (±1 a ±36 semitonos).
- **GLISSANDO**: el grano nace en su tono y se desliza hasta el intervalo (+), o al revés (−).
  El número es el % del grano que dura el deslizamiento. Nunca se oye "llegar" a la nota.
- **DERIVA**: en vez de elegir un grado al azar en cada grano, todos van al mismo y ese grado cambia
  muy de vez en cuando a uno vecino. Es un acorde que muta despacio.
- **TONO X DIST.**: los granos que caen lejos del cabezal (por la DISPERSIÓN) son más probables de
  transponerse y saltan más lejos. El centro queda limpio y los bordes se transforman.
- **DESAFINACIÓN**: unos cents al azar en cada grano (coro, cinta).

Para empezar: ESCALA ARMÓNICOS, PROB. TONO 15 %, RANGO ±24, GLISSANDO +60 %, DESAFINACIÓN 8 ct.

## Modulación

Hay **21 fuentes**:

| fuente | rango |
|---|---|
| LFO 1, LFO 2, LFO 3 | −1..+1 |
| JOY IZQ X / Y, JOY DER X / Y | −1..+1 |
| JOY IZQ X 2 / Y 2, JOY DER X 2 / Y 2 | −1..+1: la 2.ª capa (START / SELECT mantenido), queda fija al soltar |
| **BOTÓN L**, **BOTÓN R** | 0 suelto, 1 mientras lo pulsas (momentáneo) |
| **BOTÓN L HOLD**, **BOTÓN R HOLD** | cada pulsación lo enciende o lo apaga (toggle) |
| **CLIC L3**, **CLIC R3** / **… HOLD** | pulsar los joysticks: igual que BOTÓN L / R, momentáneo o toggle |
| ENVOLVENTE | el volumen de la entrada: 0 en silencio, 1 a tope |
| AZAR GRANO | un valor al azar nuevo en cada grano |

Cualquier fuente puede ir a cualquier parámetro, con una cantidad de −100 % a +100 %. Esto incluye
los parámetros de los LFO (un joystick puede acelerar un LFO), las listas (MODO, ESCALA,
TRAYECTORIA…) y DRY/WET.

**Momentáneo o hold** se elige en cada ruteo, eligiendo BOTÓN L o BOTÓN L HOLD como fuente. Así un
mismo botón puede ser momentáneo para una cosa y toggle para otra. RAMPA BOTONES (en SIST.) suaviza
la subida y la bajada: con 1–2 s, un botón hace un *swell*.

Hay dos formas de editar los ruteos; las dos tocan lo mismo:

1. **INFO (X)**, como en la Blackbox: ponte sobre un parámetro (por ejemplo TONO) y pulsa X. Aparecen
   3 slots con **FUENTE** y **CANTIDAD**. ← → cambian la fuente o la cantidad, START la quita, y L2/R2
   pasan al parámetro anterior o siguiente sin salir. Si el parámetro tiene más de 3 fuentes, las
   demás están en la matriz.
2. **MATRIZ (SELECT + X)**: la lista de todos los ruteos (fuente > destino, cantidad). ← → ajustan,
   START quita, y X abre el INFO de ese destino.

En la lista, un parámetro modulado lleva `~` junto al nombre y una marca violeta en su barra que
muestra dónde está ahora mismo. La modulación suma en la escala de la barra: +100 % recorre todo el
rango, y el resultado se recorta en los extremos.

Ejemplos:
- **Congelar mientras pulsas**: INFO de FREEZE → slot 1: BOTÓN L, +100 % (con +50 % el botón frena a media velocidad).
- **Reverb infinita en toggle**: INFO de CONGELAR (REVERB) → BOTÓN R HOLD, +100 %.
- **Escanear el bucle con la mano**: STRETCH, VELOCIDAD 0 %, SCAN 50 % → JOY DER X +50 %.
- **Un joystick controla un LFO**: LFO 1 (RAMPA SUBE) → SCAN +50 %, y JOY IZQ Y → LFO 1 VELOCIDAD +40 %.
- **Tocar más fuerte = más granos**: ENVOLVENTE → DENSIDAD +40 %.
- **Granos todos distintos**: AZAR GRANO → TAMAÑO +25 % y → FILTRO GRANO…
- **Swell de efectos**: RAMPA BOTONES 1500 ms; BOTÓN L → DRY/WET +60 % y → REVERB MEZCLA +50 %.

## MOTION y ESTÉREO

- **ESTÉREO** trabaja como un *imager* (inspirado en el S1 de Waves): ANCHO separa medio y lados,
  ROTACIÓN gira la imagen y GRAVES MONO deja los graves en el centro.
- **MOTION** mueve el sonido por una trayectoria (inspirado en el Brauer Motion):
  - **PROFUNDIDAD**: cuánto se mueve de izquierda a derecha.
  - **DELANTE/ATRÁS**: cuánto se nota la distancia. Detrás, el sonido se oscurece y baja de nivel;
    al lado, un oído lo oye una fracción de milisegundo antes (efecto Haas).
  - **CÍRCULO** y **OCHO** usan las dos dimensiones; **PÉNDULO** solo izquierda y derecha.
  - Todo es modulable: por ejemplo, un joystick en PROFUNDIDAD.

## Memorias y morph

- **MEMORIA**: elige 1–8; **CARGAR** con →; **GUARDAR** con → dos veces seguidas (para no pisar una
  por error). Guarda los parámetros y la modulación en `memorias/N.cfg`, no la configuración de SIST.
- **MORPH**: elige MEMORIA A y MEMORIA B (ya guardadas) y mueve **MORPH A>B**. Todos los parámetros
  pasan de A a B; las listas cambian a mitad de camino. Rutea un joystick a MORPH A>B para pasar de
  un sonido a otro con la mano.

## Grabar la salida

SELECT + Y (o ENTRADA → GRABAR SALIDA) graba lo que suena en `grabaciones/granubrick-FECHA-HORA.wav`
(48 kHz, 16 bits, estéreo). En la cabecera parpadea `OUT` mientras graba.

## PUERTA

ENTRADA → PUERTA: por debajo de ese nivel no se graba en el búfer de LIVE, así no se llena de
silencio entre frase y frase. En OFF graba siempre.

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

## Interfaces USB: elegir entrada, salida y canales

**Lo que GranuBrick hace solo con las tarjetas de sonido:**
- **Mixer interno de la interfaz**: hay interfaces (por ejemplo Behringer UMC) que tras
  reconectarse o despertar dejan su volumen de captura interno en −127 dB: la entrada se ve
  conectada pero no suena. GranuBrick enciende los interruptores de captura y salida de las
  interfaces USB y sube a 0 dB los volúmenes que estén por debajo de −20 dB, al arrancar y cada 2 s.
- **PipeWire suelta la tarjeta**: al usar una tarjeta "(ALSA directo)", GranuBrick apaga su
  perfil en PipeWire (`pactl set-card-profile … off`) para poder abrirla, y se lo devuelve
  cuando dejas de usarla o al salir. Si la app se cierra de golpe, `GranuBrick.sh` lo devuelve.
- **Parlantes de la Brick por ALSA directo**: el DAC del códec puede quedar en 0 sin PipeWire;
  se sube a 0 dB mientras GranuBrick lo usa y se restaura al salir.
- **CPU en "performance"** mientras la app está abierta (evita cortes); al salir vuelve a como estaba.

**¿No suena la salida?** En **AUDIO → TONO DE PRUEBA** (→) suena un pitido de 440 Hz en la
salida elegida, aunque no entre nada; a la derecha dice si la salida está funcionando o DETENIDA.
Si un error detiene la salida o la entrada ALSA directa, aparece en rojo y se reabre sola.
**GranuBrick-diagnostico** prueba además cada tarjeta con pitidos (440 Hz en 1+2, 880 Hz en 3+4,
1320 Hz en 5+6, 1760 Hz en 7+8) y anota en `diagnostico.txt` qué pasó con cada una.

En `granubrick.log` quedan líneas `mixer …` y `PipeWire soltó …` con lo que se cambió.

Página **AUDIO** (la penúltima):

- **SISTEMA**: por dónde habla con el audio. Con *pulseaudio* o *pipewire* (lo normal en Knulli) la
  interfaz aparece con el nombre que le da el sistema. Si no aparecen todos sus canales, prueba
  **alsa**: ahí se ve cada tarjeta directamente (`hw:CARD=...`), con todos sus canales.
- **ENTRADA**: el dispositivo (o un `.wav`).
- **CANALES ENTRADA**: primero los pares (1+2, 3+4…) y después cada canal suelto (`3 mono` = el
  canal 3 a los dos lados). Muestra cuántos canales tiene el dispositivo: `3+4 (de 4)`.
- **SALIDA**: POR DEFECTO o un dispositivo concreto.
- **CANALES SALIDA**: el par donde sale el granulador (los demás quedan en silencio) o un canal
  suelto (sale en mono).

Con **alsa**, la salida POR DEFECTO suele estar *ocupada* (PipeWire tiene la tarjeta de la
consola): la app prueba entonces las otras salidas libres (por ejemplo la de la interfaz USB) y, si
no hay ninguna, vuelve sola al sistema anterior. Si tu interfaz es estéreo (`de 2`), no hace falta
alsa: elige la interfaz en ENTRADA/SALIDA con pipewire o pulseaudio.

Con **alsa**, los canales de las interfaces USB se leen de `/proc/asound` (lo que el propio Linux
dice de la tarjeta), así que aparecen todos: por ejemplo `5+6 (de 8)`.

**Lo recomendado con una interfaz USB**: SISTEMA = el que diga **(auto)**; en ENTRADA y en SALIDA,
las que dicen **(ALSA, N can.)**, por ejemplo `EP-136 (ALSA, 8 can.)`. Esas se abren directas en la
tarjeta, con todos sus canales, sin pasar por PipeWire ni por SDL. Para oír por la Brick, en SALIDA
elige POR DEFECTO.

Si un sistema no arranca o no tiene ninguna salida libre, la app prueba el anterior y luego el
automático (el que SDL elige solo, marcado «(auto)»), y dice en rojo por qué.

Todo se guarda y se recupera al abrir. Si el sistema no informa de los canales (SDL antigua) se abre
en estéreo; se puede forzar en `granubrick.cfg` con `forzar_canales_entrada 4` /
`forzar_canales_salida 4`. `GranuBrick-diagnostico` lista cada sistema con sus dispositivos y canales.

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

Los nombres que acepta son `up down left right l1 r1 l2 r2 a b x y select start menu l3 r3`.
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
build/render entrada.wav salida.wav 8 pitch_prob=15 scale=2 gliss=60 rev_mix=40 mod=btnl:freeze:100 btnl_on@3 btnl_off@5
```

`build/render` sin argumentos explica la sintaxis.

## Archivos

- `src/engine.c`: el motor (granos, búferes, tono, efectos, LFO, modulación). No depende de nada.
- `src/main.c`: audio en vivo, pantalla y botones (SDL2).
- `src/font.h`: fuente de mapa de bits, generada desde DejaVu Sans Mono con `tools/gen_font.py`.
