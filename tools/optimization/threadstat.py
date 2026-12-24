#!/usr/bin/env python3
"""Resume a saida de threadstat.sh.

  threadstat.py <saida.txt> [--top 20]
"""
import argparse
from collections import defaultdict


def parse(path):
    meta, cores, threads, sysrows, extra = {}, defaultdict(list), defaultdict(list), [], []
    with open(path, encoding='utf-8', errors='replace') as f:
        for line in f:
            p = line.split()
            if not p:
                continue
            if p[0] == 'meta':
                meta[p[1]] = p[2]
            elif p[0] == 'core' and len(p) == 5:
                cores[int(p[2])].append((float(p[1]), int(p[3]), int(p[4])))
            elif p[0] == 'thr' and len(p) >= 13:
                threads[p[2]].append((float(p[1]), p[3], [int(x) for x in p[4:13]], p[13] if len(p) > 13 else ''))
            elif p[0] == 'sys' and len(p) >= 7:
                sysrows.append(p[1:])
            elif p[0] not in ('fim',):
                extra.append(line.rstrip())
    return meta, cores, threads, sysrows, extra


def number(text):
    try:
        return float(text)
    except ValueError:
        return None


def summarize(path, top):
    meta, cores, threads, sysrows, extra = parse(path)
    hz = float(meta.get('hz', 100))
    rows = []
    for tid, s in threads.items():
        if len(s) < 2:
            continue
        dt = s[-1][0] - s[0][0]
        if dt <= 0:
            continue
        # campos: ticks, nucleo, vol, invol, run_ns, espera_ns, migracoes, prio, nice
        first, last = s[0][2], s[-1][2]
        per_core = defaultdict(int)
        seen_moves = 0
        for prev, cur in zip(s, s[1:]):
            per_core[cur[2][1]] += cur[2][0] - prev[2][0]
            seen_moves += cur[2][1] != prev[2][1]
        total = sum(per_core.values())
        rows.append({
            'tid': tid, 'name': 'principal(ui)' if tid == meta.get('pid') else s[-1][1],
            'cpu': (last[0] - first[0]) / hz / dt * 100,
            'cores': ' '.join('%d:%d%%' % (c, round(100 * v / total)) for c, v in sorted(per_core.items()) if total and v),
            'vol': (last[2] - first[2]) / dt,
            'invol': (last[3] - first[3]) / dt,
            'wait': (last[5] - first[5]) / 1e6 / dt,
            # -1 = o kernel nao expoe /proc/<tid>/sched: so ha as trocas de nucleo vistas entre amostras
            'mig': (last[6] - first[6]) / dt if last[6] >= 0 else None,
            'moves': seen_moves,
            'prio': '%d/%d' % (last[7], last[8]), 'aff': s[-1][3],
        })
    rows.sort(key=lambda r: -r['cpu'])

    print('thread | cpu% | nucleos (% do tempo da thread) | espera ms/s | trocas vol/s | invol/s | migr/s | prio/nice | afinidade')
    for r in rows[:top]:
        mig = '%.1f' % r['mig'] if r['mig'] is not None else '(%d vistas)' % r['moves']
        print('%s | %.1f | %s | %.1f | %.0f | %.0f | %s | %s | %s' % (
            r['name'], r['cpu'], r['cores'], r['wait'], r['vol'], r['invol'], mig, r['prio'], r['aff']))
    print('threads: %d, soma %.1f%% de um nucleo' % (len(rows), sum(r['cpu'] for r in rows)))

    usage = []
    for c, s in sorted(cores.items()):
        total = s[-1][2] - s[0][2]
        if total > 0:
            usage.append('nucleo %d %.0f%%' % (c, 100 * (s[-1][1] - s[0][1]) / total))
    print(' | '.join(usage))

    freqs = [v for v in (number(r[1]) for r in sysrows) if v is not None]
    temps = [v for v in (number(r[2]) for r in sysrows) if v is not None]
    power = [abs(number(r[3]) * number(r[4])) / 1e12 for r in sysrows
             if number(r[3]) is not None and number(r[4]) is not None and r[5] == 'Discharging']
    line = []
    if freqs:
        line.append('freq media %.0f MHz' % (sum(freqs) / len(freqs) / 1000))
    if temps:
        line.append('temp max %.1f C' % (max(temps) / 1000))
    line.append('potencia media %.2f W' % (sum(power) / len(power)) if power
                else 'potencia: sem leitura em bateria')
    print(', '.join(line))
    for l in extra:
        print(l)


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('file')
    ap.add_argument('--top', type=int, default=20)
    a = ap.parse_args()
    summarize(a.file, a.top)
