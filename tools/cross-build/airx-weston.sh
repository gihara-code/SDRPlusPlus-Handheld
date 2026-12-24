#!/bin/bash
P=/storage/roms/ports; AB=$P/_ab
rm -rf $AB; mkdir -p $AB; unzip -q /storage/sdrpp-airx-old.zip -d $AB
cp /tmp/airx-weston-launcher.sh "$AB/SDR++ Air X Weston.sh"; chmod +x "$AB/SDR++ Air X Weston.sh"
cp -r $P/sdrpp-airx/conf $AB/sdrpp-airx/conf; rm -f $AB/sdrpp-airx/conf/*.lock
cd $AB; rm -f sdrpp-airx/log.txt
export XDG_RUNTIME_DIR=/var/run/0-runtime-dir WAYLAND_DISPLAY=wayland-1
setsid nohup "./SDR++ Air X Weston.sh" >/tmp/ab.out 2>&1 &
sleep 22
PID=$(pgrep -f 'sdrpp.aarch64' | grep -v -f <(pgrep -f gptokeyb) | head -1)
pgrep -af 'sdrpp.aarch64|weston|gptokeyb' | cut -c1-110
if [ -z "$PID" ]; then echo "app NAO rodando"; tail -25 sdrpp-airx/log.txt; else
 t1=$(awk '{print $14+$15}' /proc/$PID/stat); sleep 20; t2=$(awk '{print $14+$15}' /proc/$PID/stat); H=$(getconf CLK_TCK)
 echo "[WESTON] app pid=$PID CPU app (% de 1 nucleo): $(( (t2-t1)*100/(20*H) ))  $(grep VmRSS /proc/$PID/status)"
 echo "   OpenGL: $(grep -E 'Using OpenGL' sdrpp-airx/log.txt | sed 's/.*INFO.....//')"
 # CPU de todo o conjunto (app + weston + gptokeyb)
 kill -TERM $PID; sleep 6
fi
pgrep -af 'sdrpp.aarch64|weston|gptokeyb|Xwayland' | cut -c1-100 || true
echo "mounts restantes: $(mount | grep -c -E 'libGL|/tmp/weston')"
