#!/bin/bash
# Amostra as threads do SDR++ no aparelho. Nao precisa de rede: grava num arquivo para buscar depois.
#   threadstat.sh <saida.txt> [segundos] [intervalo] [espera]
# Variaveis: PROC (padrao sdrpp.aarch64); no fim da janela, PERF=1 (20 s de perf por thread e funcao)
# e PERF_SCHED=1 (10 s de perf sched; o kernel do R36S nao tem os eventos).
# Experimentos (aplicados as threads do app, por padrao de nome; a primeira regra que casa vale):
#   PIN="BroadcastFM=3;audio-*=2;*=0-1"      nucleos (taskset)
#   PRIO="audio-cb=rr:20;BroadcastFM=nice:-5" rr:N, fifo:N ou nice:N
#   A thread principal (interface) chama-se "principal" nas regras.
# Linhas geradas (resumir no PC com threadstat.py):
#   core t nucleo ocupado total                                              (ticks, /proc/stat)
#   thr  t tid nome ticks nucleo trocas_vol trocas_invol run_ns espera_ns migracoes prio nice afinidade
#   sys  t cpu_khz temp_mC corrente_uA tensao_uV estado_bateria
OUT=${1:?uso: threadstat.sh <saida.txt> [segundos] [intervalo] [espera]}
DUR=${2:-120}; INT=${3:-2}; DELAY=${4:-30}
PROC=${PROC:-sdrpp.aarch64}

PID=
for i in $(seq 120); do PID=$(pidof "$PROC" | awk '{print $1}'); [ -n "$PID" ] && break; sleep 1; done
[ -n "$PID" ] || { echo "erro $PROC nao abriu" > "$OUT"; exit 1; }
sleep "$DELAY"

BAT=
for p in /sys/class/power_supply/*; do [ -r "$p/current_now" ] && [ -r "$p/voltage_now" ] && { BAT=$p; break; }; done
TZ0=/sys/class/thermal/thermal_zone0/temp
FREQ=/sys/devices/system/cpu/cpufreq/policy0/scaling_cur_freq

{
  echo "meta hz $(getconf CLK_TCK 2>/dev/null || echo 100)"
  echo "meta nucleos $(grep -c '^cpu[0-9]' /proc/stat)"
  echo "meta kernel $(uname -r)"
  echo "meta pid $PID"
} > "$OUT"

apply() {
  [ -n "${PIN:-}${PRIO:-}" ] || return 0
  local d tid name rule val pins prios
  IFS=';' read -r -a pins <<< "${PIN:-}"
  IFS=';' read -r -a prios <<< "${PRIO:-}"
  for d in /proc/$PID/task/*; do
    tid=${d##*/}
    read -r name < "$d/comm" 2>/dev/null || continue
    [ "$tid" = "$PID" ] && name=principal
    for rule in "${pins[@]}"; do
      [[ $name == ${rule%%=*} ]] || continue
      taskset -pc "${rule#*=}" "$tid" > /dev/null 2>&1 || echo "erro pin $name ${rule#*=}" >> "$OUT"
      break
    done
    for rule in "${prios[@]}"; do
      [[ $name == ${rule%%=*} ]] || continue
      val=${rule#*=}
      case $val in
        rr:*) chrt -r -p "${val#*:}" "$tid" ;;
        fifo:*) chrt -f -p "${val#*:}" "$tid" ;;
        nice:*) renice -n "${val#*:}" -p "$tid" ;;
      esac > /dev/null 2>&1 || echo "erro prio $name $val" >> "$OUT"
      break
    done
  done
}
[ -z "${PIN:-}" ] || echo "regra pin $PIN" >> "$OUT"
[ -z "${PRIO:-}" ] || echo "regra prio $PRIO" >> "$OUT"

sample() {
  local t
  read -r t _ < /proc/uptime
  awk -v t="$t" '/^cpu[0-9]/{b=$2+$3+$4+$7+$8+$9; print "core", t, substr($1,4), b, b+$5+$6}' /proc/stat
  # Um grep e um awk para todas as threads: o coletor nao pode pesar no que mede.
  grep -H '' /proc/$PID/task/*/stat /proc/$PID/task/*/status /proc/$PID/task/*/schedstat \
    /proc/$PID/task/*/sched 2>/dev/null | awk -v t="$t" '
    { i = index($0, ":"); path = substr($0, 1, i - 1); line = substr($0, i + 1); split(path, p, "/"); id = p[5]; kind = p[6] }
    kind == "stat" { name = line; sub(/^[0-9]+ \(/, "", name); sub(/\) [^)]*$/, "", name); gsub(/[ \t]/, "_", name)
      sub(/^.*\) /, "", line); split(line, f, " ")
      nm[id] = name; ticks[id] = f[12] + f[13]; prio[id] = f[16]; ni[id] = f[17]; cpu[id] = f[37] }
    kind == "status" { split(line, f, /[ \t]+/)
      if (f[1] == "voluntary_ctxt_switches:") v[id] = f[2]
      if (f[1] == "nonvoluntary_ctxt_switches:") nv[id] = f[2]
      if (f[1] == "Cpus_allowed_list:") aff[id] = f[2] }
    kind == "schedstat" { split(line, f, " "); run[id] = f[1]; wt[id] = f[2] }
    kind == "sched" && line ~ /^se\.nr_migrations/ { n = split(line, f, " "); mig[id] = f[n] }
    END { for (i in nm) printf "thr %s %s %s %d %d %d %d %.0f %.0f %d %d %d %s\n",
            t, i, nm[i], ticks[i], cpu[i], v[i], nv[i], run[i], wt[i], (i in mig) ? mig[i] : -1, prio[i], ni[i], aff[i] }'
  local c=- u=- s=-
  [ -n "$BAT" ] && { read -r c < "$BAT/current_now"; read -r u < "$BAT/voltage_now"; read -r s < "$BAT/status"; }
  # O fuel gauge do R36S tem os arquivos, mas vazios
  c=${c:--}; u=${u:--}; s=${s:--}
  echo "sys $t $(cat $FREQ 2>/dev/null || echo -) $(cat $TZ0 2>/dev/null || echo -) $c $u ${s// /_}"
}

end=$((SECONDS + DUR))
n=0
while [ $SECONDS -lt $end ] && [ -d "/proc/$PID" ]; do
  # Trocar de modo recria as threads: as regras sao reaplicadas de tempos em tempos.
  [ $((n % 5)) != 0 ] || apply
  n=$((n + 1))
  sample >> "$OUT"
  sleep "$INT"
done

if [ -n "${PERF:-}" ] && command -v perf >/dev/null && [ -d "/proc/$PID" ]; then
  D=$(mktemp -d)
  if perf record -F 199 -p "$PID" -o "$D/perf.data" -- sleep 20 > /dev/null 2>&1; then
    { echo "perf [thread, biblioteca]"
      perf report -i "$D/perf.data" --no-children --sort comm,dso --percent-limit 1 2>/dev/null | grep -E '^ +[0-9]' | head -25
      echo "perf [thread, funcao]"
      perf report -i "$D/perf.data" --no-children --sort comm,dso,sym --percent-limit 1 2>/dev/null | grep -E '^ +[0-9]' | head -45; } >> "$OUT"
  else
    echo "perf falhou" >> "$OUT"
  fi
  rm -rf "$D"
fi

if [ -n "${PERF_SCHED:-}" ] && command -v perf >/dev/null && [ -d "/proc/$PID" ]; then
  D=$(mktemp -d)
  if perf sched record -a -o "$D/sched.data" -- sleep 10 > /dev/null 2>&1; then
    { echo "perfsched latency"; perf sched latency -i "$D/sched.data" 2>/dev/null | head -40; } >> "$OUT"
  else
    echo "perfsched indisponivel" >> "$OUT"
  fi
  rm -rf "$D"
fi
echo "fim" >> "$OUT"
