#!/usr/bin/env bash
# Same steps as the X55, on the R35S/R36S files (SDRPP_PORT=r36s).
set -euo pipefail
python3 -B /src/ports/r36s/test_launcher.py
python3 /src/ports/x55/package.py stage
bash /src/ports/x55/smoke.sh
python3 /src/ports/x55/package.py archive
