# TORNA

Reproductor de DJ de dos decks para la **Trimui Brick** con **Knulli**.

![TORNA](captura.png)

- Carga archivos **WAV**, **MP3** y **FLAC** desde carpetas o desde tu biblioteca de **rekordbox**
  (memoria USB exportada o colección en XML), con tus playlists, la rejilla de golpes y el memory cue.
- Detecta el **BPM**, la rejilla al milisegundo y el **golpe 1** del compás, con forma de onda ampliada y vista general.
- **SYNC**: iguala el tempo y la fase con el otro deck, y mantiene la fase alineada mientras los dos suenan.
  Si el tema del otro deck se termina, o cargas otro tema en ese deck, el SYNC se apaga solo y el deck
  sigue al mismo tempo (el pitch no salta).
- **Ruteo por deck**: cada deck elige su salida y sus canales, así cada uno entra a un canal distinto de tu mixer.
- EQ de 3 bandas con corte total, filtro de una perilla (pasa bajos/pasa altos), gain, pitch (±8/16/50 %),
  loops de 1/8 a 32 golpes, CUE estilo CDJ, nudge, salto por golpes y crossfader.

## Instalación (Knulli)

1. Copia el contenido de `torna-knulli.zip` en la tarjeta, en `/userdata/roms/ports/`:
   ```
   /userdata/roms/ports/Torna.sh
   /userdata/roms/ports/torna/torna-aarch64
   ```
2. Pon tu música en la carpeta `music` de la partición **SHARE** de la tarjeta (`/userdata/music` en la Brick).
   En la biblioteca, SELECT guarda otra carpeta como carpeta de música.
3. En EmulationStation: **Ports > Torna** (actualiza la lista de juegos si no aparece).

La configuración se guarda en `torna/torna.cfg` y el registro de errores en `torna/torna.log`.

## Biblioteca y rekordbox (START > BIBLIOTECA)

Al abrir la biblioteca ves las **fuentes**:

- **Carpetas**: navega la tarjeta y carga WAV/MP3/FLAC sueltos.
- **rekordbox USB**: una memoria USB o SD exportada desde rekordbox. TORNA la detecta sola si tiene
  `PIONEER/rekordbox/export.pdb` (busca en `/media/*`, `/userdata`, la carpeta de música y sus carpetas superiores).
- **rekordbox XML**: un `.xml` exportado con *Archivo > Exportar colección en formato xml*, guardado en la
  carpeta de música o en la raíz de una memoria.

Dentro de rekordbox ves tus **carpetas y playlists** en el mismo orden, y **todas las pistas**
(artista, título, BPM y tono). Al cargar una pista de rekordbox:

- se usa **la rejilla de golpes de rekordbox** (incluido el golpe 1 del compás), así el SYNC y los loops
  caen donde los dejaste. El deck muestra la etiqueta **RB**.
- el deck se coloca en tu **primer memory cue** (como un CDJ).

**Preparar la memoria en rekordbox:** conecta la memoria USB (o la tarjeta SD) al computador,
arrastra tus playlists al dispositivo en rekordbox (modo Export) y espera a que termine. Luego:
- **USB por OTG**: conéctala a la Brick con un adaptador USB-C; Knulli la monta en `/media/...`.
- **Sin adaptador**: copia las carpetas `PIONEER` y `Contents` de la memoria directo dentro de
  `SHARE/music/` en la tarjeta de la Brick. TORNA la detecta sola.

Notas:
- rekordbox 6/7 sigue escribiendo `export.pdb` (Device Library). Si en las preferencias de rekordbox
  solo tienes activado *Device Library Plus*, activa también la Device Library normal.
- Con el XML, las rutas son las del computador: TORNA busca cada archivo **por su nombre** dentro de la
  carpeta del XML y de la carpeta de música. Copia la música a la tarjeta con los mismos nombres.
  Las pistas que no encuentra aparecen en rojo ("no está").
- En MP3, distintos decodificadores pueden desplazar el audio unos milisegundos; si la rejilla queda
  corrida, corrígela con SELECT + B sobre un golpe 1.

## Ruteo de salidas (START > SALIDAS)

| Preset | Qué hace | Cómo conectar |
|---|---|---|
| mezcla interna | A y B a 1-2, mezcla el crossfader de TORNA | jack o USB a un canal estéreo |
| jack: A izq / B der | A en mono por el canal izquierdo, B en mono por el derecho | jack de audífonos → cable en Y (3.5 mm estéreo a 2 mono) → dos canales del mixer |
| USB 4 canales | A en 1-2, B en 3-4 | USB-C (OTG) a una interfaz o mixer USB con 4 o más salidas |
| dos salidas | A por la salida 1, B por la salida 2 | p. ej. A por el jack y B por USB |

También puedes elegir cada cosa a mano: la salida de cada deck (S1/S2) y sus canales
(1-2, 3-4, 5-6, 7-8, o 1/2/3/4 en mono). Cuando los dos decks comparten salida y canales,
el crossfader de TORNA mezcla; si van separados, mezclas en tu mixer.

**Si en la salida aparecen solo 2 canales con una interfaz de 4:**
- El lanzador pone las tarjetas USB en el perfil `pro-audio` de PipeWire, que muestra todos los canales.
  Conecta la interfaz **antes** de abrir TORNA, o pulsa X en la pestaña SALIDAS para buscar de nuevo.
- En S1 canales elige `4` en vez de `automático`.
- Si aun así falla, edita `Torna.sh` y quita el `#` de `export SDL_AUDIODRIVER=alsa`.

**Sobre el mixer de Teenage Engineering:** que funcione por USB depende de cuántos canales
de reproducción acepte el mixer por USB. Si solo acepta estéreo, usa el preset
**jack: A izq / B der**, o **dos salidas** (un deck por el jack y el otro por USB).

## Controles

| Botón | Acción |
|---|---|
| botón amarillo izquierdo / derecho | elegir deck A / B |
| A | play / pausa |
| B | CUE: sonando → vuelve al cue; en pausa → marca el cue y suena mientras lo mantienes |
| X | SYNC on/off (el otro deck pasa a ser el maestro) |
| Y | loop on/off (con la longitud de la perilla LOOP) |
| L1 / R1 | también eligen deck A / B |
| izquierda / derecha | elegir perilla |
| arriba / abajo | girar la perilla (mantén para ir más rápido) |
| L2 / R2 | sonando: frenar / empujar; en pausa: buscar hacia atrás / adelante |
| START | menú: BIBLIOTECA / SALIDAS / AJUSTES (L1/R1 cambian la pestaña) |

### Joysticks: como tocar la tornamesa

El joystick **izquierdo** controla el deck **A** y el **derecho** el deck **B**, sin importar qué deck esté elegido.

| Movimiento | Sonando | En pausa |
|---|---|---|
| joystick solo, izquierda / derecha | frenar / empujar (más inclinación = más fuerte, hasta ±12 %) | mover despacio, para dejarlo justo en el golpe |
| joystick **apretado** + izquierda / derecha | búsqueda rápida hacia atrás / adelante | búsqueda rápida (para llegar al lugar y marcar el CUE) |

Con **SYNC** activo, el empujón **no apaga el sync**: lo que corriges queda como el nuevo desfase y el
sync lo mantiene. Al apagar y volver a encender SYNC, el desfase vuelve a 0.

### Con SELECT mantenido

| Botón | Acción |
|---|---|
| izquierda / derecha | crossfader |
| arriba / abajo | volumen master |
| L2 / R2 | saltar hacia atrás / adelante (longitud del loop, mínimo 1 golpe) |
| X / Y | BPM ÷2 / ×2 (si la detección salió al doble o a la mitad) |
| B | poner el golpe 1 del compás en lo que está sonando |
| A | cambiar vista: vertical / dos decks / un deck grande |
| **R1** | **modo GRID** para corregir la rejilla del deck elegido |

### Modo GRID: corregir la rejilla (SELECT + R1)

Para cuando un tema queda desfasado. Suena un metrónomo sobre el deck (agudo en el 1 del compás),
así escuchas si la rejilla calza con el bombo.

| Botón | Acción |
|---|---|
| A | play / pausa |
| **Y** | **tap tempo**: toca con el bombo, **empezando en el 1** del compás. Con 4 taps ya ajusta BPM y rejilla; cuantos más, más preciso. Si dejas de tocar 2 s, la siguiente serie empieza de cero |
| B | el golpe 1 del compás es lo que está sonando ahora |
| izquierda / derecha | mover la rejilla 1 ms (mantén: 10 ms) |
| arriba / abajo | BPM ±0.01 (mantén: ±0.1) |
| L1 / R1 | BPM ÷2 / ×2 |
| X | metrónomo on / off |
| botones amarillos | cambiar al otro deck |
| START | salir |

Al salir, la rejilla se **guarda para ese tema** (en `torna/rejillas.txt`) y se usa cada vez que lo cargues,
también por encima de la de rekordbox. El deck muestra la etiqueta **GRID**.

### Pestaña CONTROLES (START > CONTROLES)

| Opción | Valores |
|---|---|
| TORNAMESA | joysticks / L2-R2 / joysticks + L2-R2: qué controles hacen de plato |
| JOYSTICKS | izq = deck A, der = deck B (o al revés) |
| SENSIBILIDAD | 1 a 5: cuánto empuja o frena el joystick y qué tan rápido busca |
| ELEGIR DECK CON | botones DECK A/B / L1-R1 / ambos |
| BOTON DECK A / B | el botón que elige cada deck (de fábrica, los amarillos). Pulsa **>** y luego el botón que quieras |

Debajo está la lista de **todas las funciones** con el control asignado a cada una:

- Elige una función con arriba/abajo y pulsa **derecha (>)**: aparece "pulsa el control para…";
  pulsa el botón que quieras (o mueve el joystick, en las filas de eje). No hace falta el botón A.
- **Izquierda (<)** devuelve esa función a su control de fábrica.
- Abajo de la pantalla, **"detectado:"** muestra en vivo qué control físico llega cuando tocas algo
  (por ejemplo `botón 3 -> A`). Sirve para ver qué manda cada botón de tu Brick.
- **ASISTENTE: TODOS** pide los controles uno por uno; **VOLVER A FÁBRICA** borra todas las asignaciones.

TORNA lee todos los mandos conectados y además los dispositivos de entrada de Linux (`/dev/input`),
así que también reconoce botones que vienen por otro dispositivo, como los amarillos de la Brick.
Si al asignar no aparece nada en "detectado:", ese botón no le llega a TORNA (puede estar
reservado por el sistema).

Las asignaciones se guardan en `torna/controles.cfg`.

### Detección de tempo

Si el tema no trae rejilla de rekordbox ni una corregida por ti, TORNA la calcula al cargarlo:

- busca los golpes con el espectro del audio (bombo y caja pesan más; el "bombeo" de un pad con
  sidechain no lo confunde);
- el BPM sale de comparar el tema consigo mismo a 1, 2, 3 y 4 golpes de distancia, y se afina con
  todo el tema (acepta decimales, como 121.5 o 128.7);
- la rejilla se ajusta al milisegundo en el ataque del golpe;
- el **golpe 1** del compás se elige donde cambian la armonía y el bajo, y donde empieza a sonar el tema.

**RANGO DE BPM** (START > AJUSTES): el BPM siempre queda dentro de este rango, para que no salga a la
mitad o al doble. De fábrica es **88 - 176** (house, techno, drum & bass a 174). Para hip hop lento
usa 70 - 140; para drum & bass a 175 o más, 98 - 196. Se aplica a los temas que cargues después.
Si aun así sale a la mitad o al doble, corrígelo con SELECT + X / Y.

### Vistas (START > AJUSTES > VISTA, o SELECT + A)

- **vertical** (de fábrica): las dos formas de onda corren lado a lado de abajo hacia arriba,
  con lo que viene debajo del cabezal; a los costados, la info y las perillas de cada deck,
  y al centro abajo, la fase A/B y el crossfader.
- **dos decks**: las formas de onda horizontales, una sobre la otra.
- **un deck grande**: el deck elegido ocupa la pantalla.

## Compilar

```
make            # versión para PC (Linux, necesita libsdl2-dev), para probar
make brick      # binario aarch64 para la Brick (usa zig: pip install ziglang)
make package    # dist/torna-knulli.zip
```

En el PC: flechas, A/B/X/Y, Q/W = L1/R1, 1/2 = L2/R2, 3/4 = botones amarillos, Shift = SELECT,
Enter = START, J/L = joystick izquierdo, F/H = joystick derecho, K/G = apretar joystick.
Opciones de prueba: `./torna --window --load-a pista.wav --load-b otra.mp3 --play --sync`; F12 guarda una captura.
`tools/rbdump.c` muestra lo que TORNA lee de una biblioteca de rekordbox (`make build/rbdump`).

## Código de terceros

- [dr_mp3, dr_wav y dr_flac](https://github.com/mackron/dr_libs) de David Reid: dominio público / MIT-0.
- [font8x8](https://github.com/dhepper/font8x8) de Daniel Hepper: dominio público.
