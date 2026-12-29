# Norns

Programas para el norns. Cada carpeta es un programa independiente.

| Carpeta | Programa | Qué hace |
|---|---|---|
| `voxbox/` | VOXBOX 2.0 | Frases habladas automáticas y granulador de samples de voz |
| `espejo/` | ESPEJO 1.1 | Reconoce la nota que entra y responde con un sonido de la misma nota |
| `grindput/` | GRINDPUT 1.0 (borrador) | Convierte el audio de entrada en CC MIDI |

## Instalar

Cada programa va en su propia carpeta dentro de `~/dust/code/`. Entra al norns
con `ssh we@norns.local` y descarga el repositorio en una carpeta temporal:

```
git clone https://github.com/tsgplus100/Norns-.git /tmp/norns-programas
```

Después copia solo los programas que quieras. También puedes copiar las
carpetas desde tu computador por SFTP.

### VOXBOX

```
cp -r /tmp/norns-programas/voxbox ~/dust/code/
bash ~/dust/code/voxbox/instalar_voces.sh
```

El segundo comando instala los motores de voz y necesita internet. DECtalk
puede tardar más de media hora; para saltarlo, agrega `sin-dectalk` al final.
Piper no viene en el instalador. Abre el programa en SELECT > VOXBOX.

### ESPEJO

```
cp -r /tmp/norns-programas/espejo ~/dust/code/
mkdir -p ~/dust/audio/espejo
```

Pon en `~/dust/audio/espejo/` tus sonidos con la nota en el nombre, por ejemplo
`piano_C4.wav`. Abre el programa en SELECT > ESPEJO.

### GRINDPUT

```
cp -r /tmp/norns-programas/grindput ~/dust/code/
```

Reinicia con SYSTEM > RESTART antes de abrirlo, porque trae un motor propio en
`grindput/lib/`. No dejes dos copias de `grindput` en `~/dust/code/`:
SuperCollider falla si encuentra el mismo motor repetido.

## Si ya tenías una versión anterior

Antes los archivos estaban sueltos en la raíz del repositorio. Copia el programa
a su carpeta nueva y borra la copia antigua, para que no aparezca dos veces en
SELECT.

- Los samples, los audios guardados y las voces instaladas no se pierden: no
  dependen de la carpeta del programa.
- Los PSET sí dependen de ella. Si el programa estaba en
  `~/dust/code/OTRA/voxbox.lua`, sus PSET están en `~/dust/data/OTRA/voxbox/`.
  Cópialos a `~/dust/data/voxbox/`. Con los otros programas es igual.

## Programa nuevo

Crea una carpeta con el nombre del programa y pon adentro `nombre.lua`. Si usa
un motor propio, va en `nombre/lib/`.
