#!/usr/bin/env bash
set -euo pipefail
python3 -B /src/ports/x55/test_launcher.py
python3 /src/ports/x55/package.py stage
bash /src/ports/x55/smoke.sh
python3 /src/ports/x55/package.py archive
