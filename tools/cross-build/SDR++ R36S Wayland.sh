#!/bin/bash
# SDR++ Handheld no R36S (ROCKNIX, RK3326 Cortex-A35, 640x480).
# Sem PortMaster/Westonpack: roda direto no compositor do ROCKNIX (via XWayland, o GLFW do pacote e X11).
# Pasta: roms/ports/sdrpp-r36s/ (sdrpp.aarch64, libs.aarch64/, modules/, res/, conf/, log.txt).

SELF=$(readlink -f "$0" 2>/dev/null || echo "$0")
GAMEDIR="$(cd "$(dirname "$SELF")" && pwd)/sdrpp-r36s"
[ "$(id -u)" = 0 ] && ESUDO="" || ESUDO=${ESUDO:-sudo}

cd "$GAMEDIR" || exit 1
exec > >(tee "$GAMEDIR/log.txt") 2>&1
echo "SDR++ R36S - $(date)"
echo "kernel: $(uname -r)  DISPLAY=${DISPLAY:-nenhum}  WAYLAND_DISPLAY=${WAYLAND_DISPLAY:-nenhum}  XDG_RUNTIME_DIR=${XDG_RUNTIME_DIR:-}"

mkdir -p conf || exit 1
[ -f conf/config.json ] || cp config.default.json conf/config.json || exit 1
[ ! -f rtl_sdr_config.default.json ] || [ -f conf/rtl_sdr_config.json ] || cp rtl_sdr_config.default.json conf/rtl_sdr_config.json
chmod +x sdrpp.aarch64 run-app.sh

# Sessao grafica do ROCKNIX (sway) quando o script e iniciado fora dela (ex.: por SSH).
export XDG_RUNTIME_DIR=${XDG_RUNTIME_DIR:-/run/user/0}
if [ -z "$WAYLAND_DISPLAY" ]; then
  for s in "$XDG_RUNTIME_DIR"/wayland-*; do [ -S "$s" ] && { export WAYLAND_DISPLAY=$(basename "$s"); break; }; done
fi
if [ -z "$DISPLAY" ]; then
  for s in /tmp/.X11-unix/X*; do [ -S "$s" ] && { export DISPLAY=":${s##*X}"; break; }; done
fi
# GLFW 3.4 escolhe Wayland nativo quando nao ha DISPLAY: assim o OpenGL usa a GPU (EGL/panfrost) e nao o swrast do XWayland.
[ "${SDRPP_X11:-0}" = 1 ] || unset DISPLAY
export XDG_SESSION_TYPE=wayland
# O plugin GTK do libdecor aborta neste sistema (icones ausentes): sem ele o GLFW usa a janela sem decoracao.
export LIBDECOR_PLUGIN_DIR=${LIBDECOR_PLUGIN_DIR:-/nonexistent}
echo "usando DISPLAY=${DISPLAY:-nenhum} WAYLAND_DISPLAY=${WAYLAND_DISPLAY:-nenhum}"
[ -n "$DISPLAY" ] || echo "AVISO: sem servidor X (XWayland). O GLFW deste pacote precisa dele."

# Governors em performance enquanto roda; restaura ao sair.
set_val() { [ -n "$1" ] && [ -n "$2" ] && [ -e "$1" ] && echo "$2" | $ESUDO tee "$1" > /dev/null 2>&1; }
declare -A OLD
for f in /sys/devices/system/cpu/cpufreq/policy*/scaling_governor /sys/class/devfreq/*gpu*/governor; do
  [ -e "$f" ] && OLD[$f]=$(cat "$f" 2>/dev/null) && set_val "$f" performance
done
restore() { for f in "${!OLD[@]}"; do set_val "$f" "${OLD[$f]}"; done; }
trap restore EXIT

# O pad e lido direto do evdev quando o GLFW nao o ve; o cursor virtual (R3) desenha o proprio ponteiro.
SDRPP_AUDIO_BUFFER_MS=${SDRPP_AUDIO_BUFFER_MS:-40} SDRPP_AUDIO_FIFO_MS=${SDRPP_AUDIO_FIFO_MS:-200} "$GAMEDIR/run-app.sh"
exit $?
