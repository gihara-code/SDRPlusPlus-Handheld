#!/bin/bash
# Benchmark do SDR++ no aparelho (ROCKNIX). Roda NO APARELHO, como root.
#   bench.sh <pasta do port> <launcher.sh> <rotulo> [segundos]
# Abre o app pelo launcher, mede CPU, memoria, clocks e temperatura, tira uma captura de tela e
# encerra so o sdrpp (o launcher limpa o resto). conf/ e log.txt voltam ao estado anterior.
# Resultados em /tmp/sdrpp-bench/<rotulo>/.
# Opcoes (variaveis de ambiente):
#   BENCH_CONFIG_SED / BENCH_RTL_SED / BENCH_RADIO_SED  expressao sed aplicada a config.json,
#       rtl_sdr_config.json ou radio_config.json so durante a medicao
#   BENCH_SKIP_IDLE=1  pula a medicao em repouso
#   BENCH_PERF=1       depois da janela, 20 s de perf (onde a CPU e gasta)
set -u
GAMEDIR=$1; LAUNCHER=$2; LABEL=$3; DUR=${4:-180}
OUT=/tmp/sdrpp-bench/$LABEL; rm -rf "$OUT"; mkdir -p "$OUT"
HZ=$(getconf CLK_TCK 2>/dev/null || echo 100)

if pidof sdrpp.aarch64 >/dev/null; then echo "sdrpp ja esta rodando; feche antes"; exit 1; fi
# Uma medicao por vez no aparelho.
LOCK=/tmp/sdrpp-bench.lock
mkdir "$LOCK" 2>/dev/null || { echo "outra medicao em andamento ($LOCK)"; exit 1; }
trap 'rmdir "$LOCK"' EXIT

# Mesmo ambiente que o EmulationStation passa aos ports.
ES=$(pidof emulationstation | awk '{print $1}')
if [ -n "$ES" ]; then
  while IFS= read -r -d '' v; do
    case $v in XDG_*|WAYLAND_DISPLAY=*|DISPLAY=*|SDL_*|HOME=*) export "$v" ;; esac
  done < "/proc/$ES/environ"
fi

cp -a "$GAMEDIR/conf" "$OUT/conf.bak"
[ -f "$GAMEDIR/log.txt" ] && cp -a "$GAMEDIR/log.txt" "$OUT/log.before.txt"
# Restaura tambem se a medicao for interrompida (queda do SSH, Ctrl+C).
trap 'cp -a "$OUT/conf.bak/." "$GAMEDIR/conf/"; [ -f "$OUT/log.before.txt" ] && cp -a "$OUT/log.before.txt" "$GAMEDIR/log.txt"; rmdir "$LOCK"' EXIT

[ -z "${BENCH_CONFIG_SED:-}" ] || sed -i "$BENCH_CONFIG_SED" "$GAMEDIR/conf/config.json"
[ -z "${BENCH_RTL_SED:-}" ] || sed -i "$BENCH_RTL_SED" "$GAMEDIR/conf/rtl_sdr_config.json"
[ -z "${BENCH_RADIO_SED:-}" ] || sed -i "$BENCH_RADIO_SED" "$GAMEDIR/conf/radio_config.json"

now() { awk '{print $1}' /proc/uptime; }
cpu_total() { awk '/^cpu /{b=$2+$3+$4+$7+$8+$9; print b, b+$5+$6}' /proc/stat; }
# pid ticks nome
snap() {
  cat $1 2>/dev/null | awk '{pid=$1; n=$0; sub(/^[0-9]+ \(/,"",n); sub(/\) [^)]*$/,"",n); gsub(/ /,"_",n)
    r=$0; sub(/^.*\) /,"",r); split(r,f," "); print pid, f[12]+f[13], n}'
}
delta() { # arquivo_a arquivo_b segundos
  awk -v hz="$HZ" -v s="$3" 'NR==FNR{a[$1]=$2; next} { d=$2-(($1 in a)?a[$1]:0); if (d>0) printf "%.1f %s %s\n", d*100/(hz*s), $3, $1 }' "$1" "$2" | sort -rn
}
total_pct() { awk -v a="$1" -v b="$2" 'BEGIN{split(a,x," "); split(b,y," "); printf "%.1f", (y[1]-x[1])*100/(y[2]-x[2])}'; }
temps() { for z in /sys/class/thermal/thermal_zone*; do printf '%s=%s ' "$(cat $z/type)" "$(cat $z/temp)"; done; }
GPU=$(ls -d /sys/class/devfreq/*gpu* 2>/dev/null | head -1)

if [ -z "${BENCH_SKIP_IDLE:-}" ]; then
  echo "=== repouso (30 s, sem o app)  temp: $(temps)"
  snap '/proc/[0-9]*/stat' > "$OUT/idle.a"; c0=$(cpu_total); t0=$(now)
  sleep 30
  snap '/proc/[0-9]*/stat' > "$OUT/idle.b"; c1=$(cpu_total); t1=$(now)
  S=$(awk -v a="$t0" -v b="$t1" 'BEGIN{print b-a}')
  echo "sistema: $(total_pct "$c0" "$c1")% dos 4 nucleos; MemAvailable $(awk '/MemAvailable/{print $2}' /proc/meminfo) kB"
  delta "$OUT/idle.a" "$OUT/idle.b" "$S" | head -5
fi

rm -f "$GAMEDIR/log.txt"
start=$(now)
setsid nohup "$LAUNCHER" > "$OUT/launch.out" 2>&1 < /dev/null &
LPID=$!
ready=
for i in $(seq 300); do
  grep -q 'RtAudio stream open' "$GAMEDIR/log.txt" 2>/dev/null && { ready=$(awk -v a="$start" -v b="$(now)" 'BEGIN{printf "%.1f", b-a}'); break; }
  sleep 0.2
done
PID=$(pidof sdrpp.aarch64 | awk '{print $1}')
if [ -z "$PID" ]; then echo "APP NAO ABRIU"; tail -40 "$GAMEDIR/log.txt"; tail -20 "$OUT/launch.out"; else
  echo "=== partida: ${ready:-?} s ate o audio abrir (pid $PID)"
  sleep 20
  WAYLAND_DISPLAY=${WAYLAND_DISPLAY:-wayland-1} grim "$OUT/screen.png" 2>/dev/null

  echo "=== medindo ${DUR} s  temp no inicio: $(temps)"
  snap '/proc/[0-9]*/stat' > "$OUT/run.a"; snap "/proc/$PID/task/*/stat" > "$OUT/thr.a"; c0=$(cpu_total); t0=$(now)
  [ -z "${BENCH_THREADS:-}" ] || { bash /tmp/sdrpp-bench/threadstat.sh "$OUT/threads.txt" "$DUR" 2 0 & TPID=$!; }
  echo "t rss_kB mem_avail_kB cpu_khz gpu_hz cpu_mC gpu_mC" > "$OUT/samples.txt"
  end=$(awk -v a="$t0" -v d="$DUR" 'BEGIN{printf "%d", a+d}')
  while [ "$(now | cut -d. -f1)" -lt "$end" ] && [ -d "/proc/$PID" ]; do
    sleep 5
    echo "$(now) $(awk '/VmRSS/{print $2}' /proc/$PID/status) $(awk '/MemAvailable/{print $2}' /proc/meminfo) $(cat /sys/devices/system/cpu/cpufreq/policy0/scaling_cur_freq) $(cat $GPU/cur_freq 2>/dev/null) $(cat /sys/class/thermal/thermal_zone0/temp) $(cat /sys/class/thermal/thermal_zone1/temp)" >> "$OUT/samples.txt"
  done
  snap '/proc/[0-9]*/stat' > "$OUT/run.b"; snap "/proc/$PID/task/*/stat" > "$OUT/thr.b"; c1=$(cpu_total); t1=$(now)
  S=$(awk -v a="$t0" -v b="$t1" 'BEGIN{print b-a}')
  [ -d "/proc/$PID" ] || echo "AVISO: o app morreu durante a medicao"
  echo "janela: $S s  temp no fim: $(temps)"
  [ -z "${BENCH_THREADS:-}" ] || { wait "$TPID"; echo "=== threads"; cat "$OUT/threads.txt"; echo "=== fim threads"; }
  echo "sistema: $(total_pct "$c0" "$c1")% dos 4 nucleos"
  echo "--- processos (% de um nucleo)"; delta "$OUT/run.a" "$OUT/run.b" "$S" | head -10
  echo "--- threads do sdrpp (% de um nucleo)"; delta "$OUT/thr.a" "$OUT/thr.b" "$S" | head -10
  echo "--- medias das amostras"
  awk 'NR>1{n++; r+=$2; m+=$3; c+=$4; g+=$5; if($6>x)x=$6; if($7>y)y=$7} END{if(n) printf "rss %.0f MB, mem livre %.0f MB, cpu %.0f MHz, gpu %.0f MHz, max cpu %.1f C, max gpu %.1f C (%d amostras)\n", r/n/1024, m/n/1024, c/n/1000, g/n/1e6, x/1000, y/1000, n}' "$OUT/samples.txt"

  if [ -n "${BENCH_PERF:-}" ]; then
    echo "--- perf 20 s"
    perf record -F 199 -p "$PID" -o "$OUT/perf.data" -- sleep 20 >/dev/null 2>&1
    echo "[thread, biblioteca]"; perf report -i "$OUT/perf.data" --no-children --sort pid,dso --percent-limit 3 2>/dev/null | grep -E '^ +[0-9]' | head -20
    echo "[funcao]"; perf report -i "$OUT/perf.data" --no-children --sort dso,sym --percent-limit 2 2>/dev/null | grep -E '^ +[0-9]' | head -25
  fi

  # A saida do app vai por um pipe (buffer cheio): sem descarregar, o SIGTERM perde as ultimas linhas.
  timeout 20 gdb -p "$PID" -batch -ex 'call (int)fflush((void*)0)' >/dev/null 2>&1
  kill -TERM "$PID" 2>/dev/null
  for i in $(seq 100); do kill -0 "$LPID" 2>/dev/null || break; sleep 0.3; done
fi

cp -a "$GAMEDIR/log.txt" "$OUT/log.txt" 2>/dev/null
cp -a "$GAMEDIR/conf" "$OUT/conf.used"  # o que o app de fato usou
cp -a "$OUT/conf.bak/." "$GAMEDIR/conf/"
[ -f "$OUT/log.before.txt" ] && cp -a "$OUT/log.before.txt" "$GAMEDIR/log.txt"
echo "=== app (log)"; grep -E 'Handheld (load|display)|Audio FIFO|Audio buffer|New DSP samplerate|tuner|ERROR|egmentation' "$OUT/log.txt" | sed 's/\x1b\[[0-9;]*m//g'
echo "=== sobras"; pgrep -af 'sdrpp|weston|Xwayland|gptokeyb' | grep -v bench.sh || echo "nenhum processo"; mount | grep -c ' /tmp/weston ' | sed 's/^/mounts em \/tmp\/weston: /'
