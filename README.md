# aeolus-esp32

Banco de medida de [libaeolus](../libaeolus) sobre ESP32: **cuántas voces
sostiene el motor en silicio real y cuánta memoria gasta**.

Es el cuarto repo de la familia, y a propósito **no es todavía un sintetizador**.
No hay salida I2S. Antes de invertir en el port completo hay una pregunta sin
responder —si la CPU llega— y meter audio por medio solo añadiría variables a
algo que aún no sabemos si es viable.

```
libaeolus  ──►  aeolus-wasm  ──►  aeolus-web
    │            componente        aplicación
    └────────►  aeolus-esp32
                banco de medida (este)
```

## Qué mide

Al arrancar, por el puerto serie:

- Memoria interna y PSRAM libres antes y después de crear el motor.
- Cuánto tarda `aeolus_create()` (genera la onda de cada tubo).
- Un barrido de 1 a 12 notas: microsegundos por bloque de 64 muestras y el
  **factor sobre tiempo real**, con veredicto por fila.
- El coste de la reverb por convolución, seca contra húmeda.

El presupuesto es fijo: un bloque de 64 muestras a 44,1 kHz dura **1451 µs**.
Todo lo que pase de ahí no llega.

## Uso

```bash
git -c protocol.file.allow=always submodule update --init --recursive
scripts/setup-idf.sh          # solo la primera vez: instala ESP-IDF 5.3
source ~/esp/esp-idf/export.sh
scripts/prepare.sh 4          # juego de recursos con 4 rangos
idf.py set-target esp32s3
idf.py build flash monitor
```

Si ya tienes ESP-IDF 5.3 con el toolchain de esp32s3, sáltate `setup-idf.sh`.
En Ubuntu 20.04 ese script resuelve dos cosas: falta `python3-venv`
(instálalo con apt antes), y ESP-IDF 5.3 trae un `esptool` que exige
`argcomplete>=3`, que a su vez pide Python 3.9+ — lo baja a 4.7.0, que no
tiene esa dependencia.

`scripts/prepare.sh` hace lo que el build de ESP-IDF no puede: compila `binres`
nativo (el generador corre en la máquina de compilación, no en el chip) y arma
un juego de recursos reducido. El argumento es el número de rangos.

Necesita ESP-IDF v5.3 o superior y Python 3.

## Por qué hace falta recortar

Números medidos en escritorio con el motor real, antes de tocar nada:

| Configuración | RSS |
|---|---|
| 85 rangos, IRs reales, 512 voces | **306 MB** |
| 5 rangos, IRs reales, 512 voces | 219 MB |
| 5 rangos, IRs mínimas, 512 voces | 190 MB |
| 1 rango, IRs mínimas, 512 voces | 187 MB |
| 1 rango, IRs mínimas, **64 voces** | **29 MB** |

El coste fijo **no era la reverb: era el pool de voces**. Cada `Voice` reserva
una `DelayLine` de un segundo entero (176 KB) y el pool son 512 — unos 158 MB
solo en existir, independientemente de los registros.

Y ese retardo sirve para que el *chiff* del ataque suene antes que el armónico:
es medio periodo del fundamental, **como mucho ~1400 muestras**. El segundo
entero sobra treinta veces.

De ahí las tres palancas que usa este repo, todas en libaeolus y todas con el
valor original por defecto (el golden test del core sigue pasando):

| Palanca | Aquí | Ahorro |
|---|---|---|
| `AEOLUS_MAX_VOICES` | 24 (de 512) | ~170 MB |
| `AEOLUS_VOICE_DELAY_SAMPLES` | 2756 (de 44100) | 4,3 MB con 24 voces |
| `AEOLUS_DATA_DIR` | `data-min/` | los modelos son 16 KB cada uno |

Con las tres, la misma configuración que va al chip mide **13,5 MB en nativo**,
de los cuales unos 3-4 MB son sobrecarga del proceso de escritorio. Debería
caber en los 8 MB de PSRAM de un ESP32-S3, pero eso lo dirá el banco.

**La flash nunca fue el problema.** Los modelos de tubo son 16 KB cada uno; lo
que ocupaba eran las 10 respuestas de impulso, 6,6 de los 9,4 MB. Aquí se
sustituyen por impulsos mínimos: `engine.cpp` las referencia por símbolo y no
se pueden quitar sin tocar la fuente, pero reducirlas deja el convolver en lo
mínimo.

## La expectativa honesta sobre la CPU

En este escritorio, la configuración del chip hace **27,7× tiempo real** (150 s
de audio en 5,41 s) con un acorde de cinco notas.

Un ESP32-S3 a 240 MHz va, tirando por lo bajo, entre 50× y 150× más lento que
un núcleo de escritorio moderno en coma flotante escalar. Eso proyecta un
**0,18×–0,55× tiempo real**: lo más probable es que **no llegue** con cinco
voces, y que aguante una o dos.

Si el banco lo confirma, las salidas son bajar la frecuencia de muestreo,
recortar armónicos, pasar a coma fija, o aceptar que el ESP32 va de consola
MIDI y no de generador. Cualquiera de esas es una respuesta útil; lo que no
servía era seguir suponiendo.

## Placa

El target no está atado: se fija con `idf.py set-target`. Pero solo el
**ESP32-S3 con PSRAM** tiene margen — el ESP32 clásico no tiene ni la memoria
ni la FPU para intentarlo en serio.

## Qué no lleva, y por qué

- **Sin salida I2S**: se mide contra un buffer. El audio llega cuando se sepa
  que hay CPU para generarlo.
- **Sin libMTSClient**: carga la afinación externa con `dlopen`. El motor cae
  solo a 12-TET.
- **Sin hilos**: `AEOLUS_NO_THREADS=1`, igual que la build WASM. La convolución
  se queda síncrona.

## Licencia

GPL-3.0, heredada de libaeolus.
