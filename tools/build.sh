#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
: "${IDF_PATH:?Source ESP-IDF v5.4.2 export.sh first}"
if [ ! -d build/retro-go ]; then python3 tools/prepare.py; fi
cd build/retro-go
python3 rg_tool.py --target micro-retro --no-networking build-img launcher retro-core gbsp
