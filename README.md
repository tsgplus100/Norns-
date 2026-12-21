# Norns

Programas para el norns. Cada carpeta es un programa independiente.

| Carpeta | Programa | Qué hace |
|---|---|---|
| `voxbox/` | VOXBOX 2.0 | Frases habladas automáticas y granulador de samples de voz |
| `espejo/` | ESPEJO 1.1 | Reconoce la nota que entra y responde con un sonido de la misma nota |
| `grindput/` | GRINDPUT 1.0 (borrador) | Convierte el audio de entrada en CC MIDI |

## Instalar

Copia al norns solo la carpeta del programa que quieras, dentro de
`~/dust/code/` (por ejemplo `~/dust/code/grindput/`), y reinicia con
SYSTEM > RESTART. No dejes dos copias de `grindput`: SuperCollider falla si
encuentra el mismo motor repetido.

Las voces de VOXBOX se instalan en el norns con `bash instalar_voces.sh`,
desde la carpeta `voxbox`.

## Programa nuevo

Crea una carpeta con el nombre del programa y pon adentro `nombre.lua`. Si usa
un motor propio, va en `nombre/lib/`.
