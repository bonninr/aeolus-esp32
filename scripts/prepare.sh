#!/bin/bash
#
# Does what the ESP-IDF build cannot do for itself:
#
#   1. Assembles a reduced resource set in data-min/.
#   2. Builds a native binres and generates BinaryData from that set.
#
#   scripts/prepare.sh [rank-count]
#
# Four ranks by default. Each rank is ~16 KB of flash and ~0.9 MB of RAM at
# startup, so this number is the main footprint lever.
#
# The 10 IRs are replaced by minimal impulses: engine.cpp references them by
# symbol and they cannot be dropped without touching the source, but shrinking
# them keeps the convolver minimal and saves 6.6 MB of flash.

set -e

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

UPSTREAM="components/libaeolus/upstream"
GENERATED="components/libaeolus/generated"
DATASET="data-min"
N_RANKS="${1:-4}"

if [ ! -f "$UPSTREAM/CMakeLists.txt" ]; then
  echo "Missing submodule $UPSTREAM. Run:" >&2
  echo "  git -c protocol.file.allow=always submodule update --init --recursive" >&2
  exit 1
fi

# --- 1. reduced resource set ------------------------------------------------

echo "==> assembling $DATASET with $N_RANKS ranks"
rm -rf "$DATASET"
mkdir -p "$DATASET/stops" "$DATASET/configs" "$DATASET/irs"

# Hand-picked ranks: a principal 8', its 4' octave, a flute and a pedal bass.
# That is the smallest registration that still sounds like an organ.
RANKS="I_principal_8 I_principal_4 flute8 P_bourdon_16 ottavina2 P_principal_8"
copied=0
for name in $RANKS; do
  [ "$copied" -ge "$N_RANKS" ] && break
  if [ -f "$UPSTREAM/data/stops/$name.ae0" ]; then
    cp "$UPSTREAM/data/stops/$name.ae0" "$DATASET/stops/"
    copied=$((copied + 1))
  fi
done
echo "    ranks copied: $copied"

cp "$UPSTREAM/data/configs/default_organ.json" "$DATASET/configs/"

# Minimal IRs carrying the real filenames.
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

print(f"    minimal IRs: {len(os.listdir(dst))}")
PYEOF

du -sh "$DATASET"

# --- 2. native binres + BinaryData ------------------------------------------

echo "==> building native binres"
mkdir -p build-host
c++ -O2 -std=c++17 -o build-host/binres "$UPSTREAM/tools/binres/binres.cpp"

echo "==> generating BinaryData"
mkdir -p "$GENERATED"
./build-host/binres "$DATASET" "$GENERATED/BinaryData.h" "$GENERATED/BinaryData.cpp"

ls -lh "$GENERATED"
echo
echo "Ready. Now:  idf.py set-target esp32s3 && idf.py build"
