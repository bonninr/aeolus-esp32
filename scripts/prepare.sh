#!/bin/bash
#
# Prepara lo que el build de ESP-IDF no puede hacer por si mismo:
#
#   1. Arma un juego de recursos reducido en data-min/.
#   2. Compila binres nativo y genera BinaryData desde ese juego.
#
#   scripts/prepare.sh [numero-de-rangos]
#
# Por defecto entran 4 rangos. Cada rango son ~16 KB de flash y ~0,9 MB de RAM
# al arrancar, asi que este numero es la palanca principal de la huella.
#
# Las 10 IRs se sustituyen por impulsos minimos: engine.cpp las referencia por
# simbolo y no se pueden quitar sin tocar la fuente, pero asi el convolver
# queda reducido a lo minimo y no se lleva 6,6 MB de flash.

set -e

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

UPSTREAM="components/libaeolus/upstream"
GENERATED="components/libaeolus/generated"
DATASET="data-min"
N_RANKS="${1:-4}"

if [ ! -f "$UPSTREAM/CMakeLists.txt" ]; then
  echo "Falta el submodulo $UPSTREAM. Ejecuta:" >&2
  echo "  git -c protocol.file.allow=always submodule update --init --recursive" >&2
  exit 1
fi

# --- 1. juego de recursos reducido ------------------------------------------

echo "==> armando $DATASET con $N_RANKS rangos"
rm -rf "$DATASET"
mkdir -p "$DATASET/stops" "$DATASET/configs" "$DATASET/irs"

# Rangos elegidos a mano: un principal 8', su octava 4', una flauta y un bajo
# de pedal. Es la registracion minima con la que un organo suena a organo.
RANKS="I_principal_8 I_principal_4 flute8 P_bourdon_16 ottavina2 P_principal_8"
copied=0
for name in $RANKS; do
  [ "$copied" -ge "$N_RANKS" ] && break
  if [ -f "$UPSTREAM/data/stops/$name.ae0" ]; then
    cp "$UPSTREAM/data/stops/$name.ae0" "$DATASET/stops/"
    copied=$((copied + 1))
  fi
done
echo "    rangos copiados: $copied"

cp "$UPSTREAM/data/configs/default_organ.json" "$DATASET/configs/"

# IRs minimas con los nombres reales.
python3 - "$UPSTREAM/data/irs" "$DATASET/irs" <<'PYEOF'
import os, struct, sys

src, dst = sys.argv[1], sys.argv[2]
os.makedirs(dst, exist_ok=True)

FRAMES, RATE, CH = 1024, 44100, 2

for name in sorted(os.listdir(src)):
    if not name.endswith('.wav'):
        continue
    body = bytearray()
    for i in range(FRAMES):
        v = int(32767 * (0.5 ** (i / 8.0))) if i < 64 else 0
        body += struct.pack('<hh', v, v)
    payload = bytes(body)
    hdr  = b'RIFF' + struct.pack('<I', 36 + len(payload)) + b'WAVE'
    hdr += b'fmt ' + struct.pack('<IHHIIHH', 16, 1, CH, RATE, RATE * CH * 2, CH * 2, 16)
    hdr += b'data' + struct.pack('<I', len(payload))
    open(os.path.join(dst, name), 'wb').write(hdr + payload)

print(f"    IRs minimas: {len(os.listdir(dst))}")
PYEOF

du -sh "$DATASET"

# --- 2. binres nativo + BinaryData ------------------------------------------

echo "==> compilando binres nativo"
mkdir -p build-host
c++ -O2 -std=c++17 -o build-host/binres "$UPSTREAM/tools/binres/binres.cpp"

echo "==> generando BinaryData"
mkdir -p "$GENERATED"
./build-host/binres "$DATASET" "$GENERATED/BinaryData.h" "$GENERATED/BinaryData.cpp"

ls -lh "$GENERATED"
echo
echo "Listo. Ahora:  idf.py set-target esp32s3 && idf.py build"
