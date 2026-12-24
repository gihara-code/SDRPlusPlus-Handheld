# uso: measure.sh "<comando de launch>"  -> mede CPU% do sdrpp.aarch64 em 10 s apos 12 s de aquecimento
cd /storage/roms/ports
export XDG_RUNTIME_DIR=/var/run/0-runtime-dir
sh -c "$1" >/dev/null 2>&1 &
LP=$!
sleep 12
PID=$(pidof sdrpp.aarch64 | awk '{print $1}')
if [ -z "$PID" ]; then echo "sdrpp nao esta rodando"; wait $LP 2>/dev/null; exit 1; fi
a=$(awk '{print $14+$15}' /proc/$PID/stat); t0=$(awk '{print $1}' /proc/uptime)
sleep 10
b=$(awk '{print $14+$15}' /proc/$PID/stat); t1=$(awk '{print $1}' /proc/uptime)
echo "pid=$PID cpu%=$(awk -v a=$a -v b=$b -v t0=$t0 -v t1=$t1 'BEGIN{printf "%.1f",(b-a)/100/(t1-t0)*100}')  threads=$(ls /proc/$PID/task | wc -l)  rss_kB=$(awk '/VmRSS/{print $2}' /proc/$PID/status)"
kill $PID 2>/dev/null; sleep 2
