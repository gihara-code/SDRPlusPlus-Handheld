#!/usr/bin/env bash
# Compila, empacota e testa um aparelho, imprimindo so o resumo. Roda no WSL como root:
#   wsl -d Ubuntu -u root --cd <raiz do repo> -- bash tools/optimization/build.sh <x55|r36s|airx|rg35xxh>
set -uo pipefail
DEV=${1:?uso: build.sh <x55|r36s|airx|rg35xxh>}
case $DEV in x55|r36s|airx|rg35xxh) ;; *) echo "aparelho desconhecido: $DEV"; exit 2 ;; esac
CB="$(cd "$(dirname "$0")/../cross-build" && pwd)"
LOG=/opt/x55/work/opt-logs; mkdir -p "$LOG"

# Os builds dividem /opt/x55: um por vez.
exec 9> /opt/x55/work/build.lock
flock -n 9 || { echo "ja ha um build em andamento"; exit 1; }

step() {
  local name=$1; shift
  local start=$SECONDS
  if "$@" > "$LOG/$name-$DEV.log" 2>&1; then
    echo "OK    $name ($((SECONDS - start)) s)"
  else
    echo "FALHA $name - log: $LOG/$name-$DEV.log"
    grep -nE 'error:|Error [0-9]|FALHA|Traceback|missing|No such' "$LOG/$name-$DEV.log" | head -15 | cut -c1-200
    exit 1
  fi
}
step build bash "$CB/build-sdrpp-$DEV-gles.sh"
step package python3 "$CB/package-gles.py" "$DEV"
step test bash "$CB/test.sh"
echo "avisos do compilador: $(grep -c 'warning:' "$LOG/build-$DEV.log")"
ls -l "$CB/../../../SDRPlusPlus-Handheld-build/dist-gles-$DEV/dist/"*.zip | awk '{print "pacote " $5 " bytes"}'
