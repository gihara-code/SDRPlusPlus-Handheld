#!/bin/bash
P=/storage/roms/ports; AB=$P/_ab
rm -rf $AB; mkdir -p $AB; unzip -q /storage/sdrpp-airx-old.zip -d $AB
cp /tmp/airx-weston-launcher.sh "$AB/SDR++ Air X Weston.sh"; chmod +x "$AB/SDR++ Air X Weston.sh"
cp -r $P/sdrpp-airx/conf $AB/sdrpp-airx/conf; rm -f $AB/sdrpp-airx/conf/*.lock
export XDG_RUNTIME_DIR=/var/run/0-runtime-dir WAYLAND_DISPLAY=wayland-1
H=$(getconf CLK_TCK)
busy() { awk '/^cpu /{print $2+$3+$4+$7+$8}' /proc/stat; }   # user nice system irq softirq
run() { # $1 dir $2 launcher $3 rotulo
  cd "$1"; rm -f sdrpp-airx/log.txt
  setsid nohup "./$2" >/tmp/ab.out 2>&1 &
  sleep 22
  PID=$(pgrep -f 'sdrpp.aarch64' | grep -v -f <(pgrep -f gptokeyb) | head -1)
  [ -z "$PID" ] && { echo "[$3] NAO rodou"; return; }
  b1=$(busy); a1=$(awk '{print $14+$15}' /proc/$PID/stat); sleep 30; b2=$(busy); a2=$(awk '{print $14+$15}' /proc/$PID/stat)
  echo "[$3] sistema todo: $(( (b2-b1)*100/(30*H) ))% de 1 nucleo | so o app: $(( (a2-a1)*100/(30*H) ))%"
  kill -TERM $PID; sleep 6
}
run $AB "SDR++ Air X Weston.sh" "Westonpack"
run $P "SDR++ Air X Wayland.sh" "Wayland+GLES (novo)"
run $AB "SDR++ Air X.sh" "XWayland (antigo)"
run $AB "SDR++ Air X Weston.sh" "Westonpack (2a)"
run $P "SDR++ Air X Wayland.sh" "Wayland+GLES (2a)"
rm -rf $AB /storage/sdrpp-airx-old.zip
echo "mounts: $(mount | grep -c -E 'libGL|/tmp/weston')"; pgrep -af 'sdrpp.aarch64|westonwrap|gptokeyb' || echo "nada rodando"
