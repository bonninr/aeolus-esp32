#!/bin/bash
#
# Installs the ESP-IDF this project builds against.
#
#   scripts/setup-idf.sh            # into ~/esp/esp-idf
#   IDF_DIR=/opt/esp scripts/setup-idf.sh
#
# Only needed once. If you already have ESP-IDF 5.3 with the esp32s3 toolchain,
# skip this and just source its export.sh.
#
# Two wrinkles on Ubuntu 20.04 (Python 3.8), both handled below:
#
#   - The installer needs python3-venv, which is not pulled in automatically.
#   - ESP-IDF 5.3 ships esptool 4.12, which requires argcomplete>=3, which
#     requires Python 3.9+. esptool 4.7.0 has no such dependency and works, and
#     ESP-IDF does not pin an esptool version, so it is stepped back here.
#
# On a distro with Python 3.10+ neither applies and the extra steps are no-ops.

set -e

IDF_DIR="${IDF_DIR:-$HOME/esp}"
IDF_TAG="${IDF_TAG:-v5.3.2}"

if ! python3 -c 'import ensurepip' 2>/dev/null; then
  echo "python3-venv is missing. Install it first:" >&2
  echo "  sudo apt-get install -y python3-venv python3-pip" >&2
  exit 1
fi

mkdir -p "$IDF_DIR"
cd "$IDF_DIR"

if [ ! -d esp-idf ]; then
  echo "==> cloning ESP-IDF $IDF_TAG (this is a large download)"
  git clone -b "$IDF_TAG" --depth 1 --recursive https://github.com/espressif/esp-idf.git
fi

cd esp-idf

echo "==> installing the esp32s3 toolchain"
./install.sh esp32s3

# shellcheck disable=SC1091
source ./export.sh

PYENV_PYTHON="$(command -v python)"

if ! python -c 'import sys; sys.exit(0 if sys.version_info >= (3, 9) else 1)'; then
  echo "==> Python 3.8 detected: stepping esptool back to 4.7.0"
  "$PYENV_PYTHON" -m pip install -q "esptool==4.7.0"
fi

echo
idf.py --version
echo
echo "Ready. In each new shell:"
echo "  source $IDF_DIR/esp-idf/export.sh"
