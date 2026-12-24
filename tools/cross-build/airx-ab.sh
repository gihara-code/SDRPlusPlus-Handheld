#!/bin/bash
P=/storage/roms/ports; AB=$P/_ab
rm -rf $AB; mkdir -p $AB
unzip -q /storage/sdrpp-airx-old.zip -d $AB
cp -r $P/sdrpp-airx/conf $AB/sdrpp-airx/conf
rm -f $AB/sdrpp-airx/conf/*.lock
measure() { # $1=launcher dir  $2=launcher name  $3=logfile
  cd "$1"; rm -f sdrpp-airx/log.txt
  setsid nohup "./$2" >/tmp/ab.out 2>&1 &
  sleep 14
  PID=$(pgrep -f 'sdrpp.aarch64' | head -1)
  if [ -z "$PID" ]; then echo "[$2] app NAO esta rodando (caiu?)"; grep -E "Segmentation|Abort" /tmp/ab.out | tail -2; return; fi
  t1=$(awk '{print $14+$15}' /proc/$PID/stat); sleep 20; t2=$(awk '{print $14+$15}' /proc/$PID/stat)
  H=$(getconf CLK_TCK)
  echo "[$2] CPU total (% de 1 nucleo): $(( (t2-t1)*100/(20*H) ))   $(grep VmRSS /proc/$PID/status)"
  echo "   OpenGL: $(grep -E 'Using OpenGL' sdrpp-airx/log.txt | sed 's/.*INFO.....//')"
  for t in /proc/$PID/task/*; do echo "$(cat $t/comm) $(awk '{print $14+$15}' $t/stat)"; done | sort -k2 -n -r | head -3 | sed 's/^/   thread: /'
  kill -TERM $PID; sleep 4; pkill -TERM -f sdrpp.aarch64 2>/dev/null; sleep 1
}
echo "== ANTIGO (XWayland)"; measure $AB "SDR++ Air X.sh"
echo "== NOVO (Wayland+GLES)"; measure $P "SDR++ Air X Wayland.sh"
echo "== ANTIGO de novo"; measure $AB "SDR++ Air X.sh"
rm -rf $AB /storage/sdrpp-airx-old.zip
pgrep -af sdrpp.aarch64 || echo "nada rodando"
