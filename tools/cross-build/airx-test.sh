#!/bin/bash
cd /storage/roms/ports
rm -f sdrpp-airx/log.txt
setsid nohup "./SDR++ Air X Wayland.sh" >/tmp/airx-launch.out 2>&1 &
LPID=$!
sleep 14
PID=$(pgrep -f 'sdrpp.aarch64' | head -1)
echo "launcher=$LPID app=$PID"
if [ -z "$PID" ]; then echo "APP NAO ESTA RODANDO"; cat /tmp/airx-launch.out; tail -30 sdrpp-airx/log.txt; exit 1; fi
t1=$(awk '{print $14+$15}' /proc/$PID/stat); sleep 10; t2=$(awk '{print $14+$15}' /proc/$PID/stat)
H=$(getconf CLK_TCK)
echo "CPU% de um core: $(( (t2-t1)*100/(10*H) ))"
grep -E "VmRSS" /proc/$PID/status
echo "--- threads por CPU"; for t in /proc/$PID/task/*; do echo "$(cat $t/comm) $(awk '{print $14+$15}' $t/stat)"; done | sort -k2 -n -r | head -4
echo "--- log"; cat sdrpp-airx/log.txt | tail -40
kill -TERM $PID; sleep 3; pgrep -f sdrpp.aarch64 >/dev/null && echo "ainda vivo" || echo "encerrado"
echo "--- governor"; cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor
