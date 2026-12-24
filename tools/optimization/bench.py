#!/usr/bin/env python3
"""Benchmark em aparelho e registro em docs/optimization/results.csv.

  bench.py run     --device x55 --label L [--dur 180] [--perf] [--no-deploy] [--allow-no-sdr]
  bench.py record  --device x55 --label L --log saida-do-bench.sh.txt
  bench.py compare --device x55

A saida e curta de proposito: o log completo fica em --keep (pasta temporaria do PC).
'run' so escreve em sdrpp-<device>-exp e "SDR++ <DEVICE> EXP.sh" no aparelho.
"""
import argparse, csv, datetime, json, re, subprocess, sys, tempfile, time
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
BUILD = REPO.parent / 'SDRPlusPlus-Handheld-build'
CSV = REPO / 'docs' / 'optimization' / 'results.csv'
FIELDS = ['date', 'device', 'label', 'commit', 'conf_hash', 'duration_s', 'startup_s', 'fps', 'cpu_pct',
          'system_pct', 'underruns_min', 'rss_mb', 'max_cpu_c', 'valid', 'notes']
LAUNCHER = {'x55': 'SDR++ X55 Wayland.sh', 'r36s': 'SDR++ R36S Wayland.sh', 'airx': 'SDR++ Air X Wayland.sh'}
EXP_NAME = {'x55': 'X55', 'r36s': 'R36S', 'airx': 'AirX'}
PORTS = '/storage/roms/ports'
ANSI = re.compile(r'\x1b\[[0-9;]*m')


def parse(text):
    """Metricas da saida de tools/cross-build/bench.sh."""
    text = ANSI.sub('', text)
    run = text[text.index('=== medindo'):] if '=== medindo' in text else ''

    def first(pattern, where=text):
        m = re.search(pattern, where, re.M)
        return m.group(1) if m else ''

    loads = re.findall(r'Handheld load: (\d+) fps, CPU \d+% of one core, [^,\n]+, (\w+)', text)
    under = [int(n) for n in re.findall(r'Audio FIFO: (\d+) underruns', text)]
    m = {
        'duration_s': first(r'^janela: ([\d.]+)', run),
        'startup_s': first(r'^=== partida: ([\d.]+)'),
        'fps': str(round(sum(int(f) for f, _ in loads) / len(loads))) if loads else '',
        'cpu_pct': first(r'^([\d.]+) sdrpp\.aarch64 ', run),
        'system_pct': first(r'^sistema: ([\d.]+)%', run),
        'underruns_min': ('%.1f' % (sum(under) / len(loads))) if loads else '',
        'rss_mb': first(r'^rss (\d+) MB'),
        'max_cpu_c': first(r'max cpu ([\d.]+) C'),
    }
    problems = []
    if not m['cpu_pct']:
        problems.append('sem medicao')
    if 'o app morreu' in text or 'APP NAO ABRIU' in text:
        problems.append('app morreu ou nao abriu')
    if not loads:
        problems.append('sem linha de carga')
    elif any(state != 'receiving' for _, state in loads):
        problems.append('parado')
    m['valid'] = 'no' if problems else 'yes'
    m['problems'] = '; '.join(problems)
    return m


def git_commit():
    out = subprocess.run(['git', '-C', str(REPO), 'describe', '--always', '--dirty'], capture_output=True, text=True)
    return out.stdout.strip()


def append(row):
    new = not CSV.exists()
    with CSV.open('a', newline='', encoding='utf-8') as f:
        w = csv.DictWriter(f, FIELDS, lineterminator='\n')
        if new:
            w.writeheader()
        w.writerow({k: row.get(k, '') for k in FIELDS})


def summary(row):
    print('{device} {label}: fps={fps} cpu={cpu_pct}% sistema={system_pct}% falhas/min={underruns_min} '
          'rss={rss_mb}MB temp={max_cpu_c}C partida={startup_s}s valido={valid} {notes}'.format(**row))


def record(args, text, commit='', conf_hash='', extra=''):
    m = parse(text)
    notes = ' | '.join(x for x in (args.notes, extra, m.pop('problems')) if x)
    row = dict(m, date=datetime.date.today().isoformat(), device=args.device, label=args.label,
               commit=commit or git_commit(), conf_hash=conf_hash, notes=notes)
    append(row)
    summary(row)


def compare(args):
    with CSV.open(encoding='utf-8') as f:
        rows = [r for r in csv.DictReader(f) if r['device'] == args.device]
    if not rows:
        sys.exit('sem resultados para ' + args.device)
    cols = ['date', 'label', 'fps', 'cpu_pct', 'underruns_min', 'rss_mb', 'valid']
    print(' | '.join(cols))
    for r in rows[-args.last:]:
        print(' | '.join(r[c] for c in cols))


class Device:
    def __init__(self, name):
        cfg = HERE / 'devices.local.json'
        if not cfg.exists():
            sys.exit('crie %s a partir de devices.example.json' % cfg)
        hosts = json.loads(cfg.read_text(encoding='utf-8')).get(name)
        if not hosts:
            sys.exit('aparelho %s sem endereco em devices.local.json' % name)
        self.host = next((h for h in hosts if self._ssh(h, 'true').returncode == 0), None)
        if not self.host:
            sys.exit('aparelho %s nao responde (%s)' % (name, ', '.join(hosts)))

    @staticmethod
    def _ssh(host, command, **kw):
        kw.setdefault('capture_output', True)
        return subprocess.run(['ssh', '-o', 'BatchMode=yes', '-o', 'ConnectTimeout=8', 'root@' + host, command], **kw)

    def sh(self, command, data=None, check=True):
        r = self._ssh(self.host, command, input=data)
        out = r.stdout.decode('utf-8', 'replace')
        if check and r.returncode != 0:
            sys.exit('falhou no aparelho: ' + (r.stderr.decode('utf-8', 'replace').strip()[-400:] or out[-400:]))
        return out


def deploy(dev, name, exp, launcher):
    package = BUILD / ('dist-gles-' + name) / 'package'
    port = package / ('sdrpp-' + name)
    if not port.is_dir():
        sys.exit('pacote ausente: rode tools/optimization/build.sh ' + name)
    # So a pasta experimental e apagada; conf.bench (a configuracao fixa das medicoes) fica.
    dev.sh('mkdir -p %s && cd %s && rm -rf libs.aarch64 modules res' % (exp, exp))
    tar = subprocess.Popen(['tar', '-C', str(port), '-cf', '-', '.'], stdout=subprocess.PIPE)
    put = subprocess.run(['ssh', '-o', 'BatchMode=yes', 'root@' + dev.host, 'tar -xf - -C ' + exp], stdin=tar.stdout)
    if tar.wait() or put.returncode:
        sys.exit('falha ao copiar o pacote')
    text = (package / LAUNCHER[name]).read_text(encoding='utf-8')
    text = text.replace('sdrpp-' + name, 'sdrpp-%s-exp' % name)
    dev.sh('cat > "%s" && chmod +x "%s"' % (launcher, launcher), data=text.encode())


def run(args):
    name = args.device
    exp = '%s/sdrpp-%s-exp' % (PORTS, name)
    launcher = '%s/SDR++ %s EXP.sh' % (PORTS, EXP_NAME[name])
    dev = Device(name)
    if dev.sh('pidof sdrpp.aarch64 || true').strip():
        sys.exit('ja existe um sdrpp rodando no aparelho: feche antes')
    if not args.allow_no_sdr and not dev.sh('lsusb | grep -iE "0bda:283[28]" || true').strip():
        sys.exit('RTL-SDR nao encontrado no aparelho (use --allow-no-sdr para so testar a abertura)')
    if not args.no_deploy:
        deploy(dev, name, exp, launcher)

    # Configuracao fixa: copiada uma vez de uma instalacao existente e reaplicada a cada medicao.
    sources = ' '.join('%s/sdrpp-%s%s/conf' % (PORTS, name, s) for s in ('-gles', '-neon', ''))
    dev.sh('cd %s || exit 1; [ -d conf.bench ] || for s in %s; do [ -d $s ] && { cp -a $s conf.bench; break; }; done; '
           'if [ -d conf.bench ]; then rm -rf conf && cp -a conf.bench conf; else mkdir -p conf; fi' % (exp, sources))
    conf_hash = dev.sh('cd %s && [ -d conf.bench ] && cat conf.bench/*config.json | sha256sum | cut -c1-8 || echo padrao'
                       % exp).strip()

    script = (REPO / 'tools' / 'cross-build' / 'bench.sh').read_bytes().replace(b'\r\n', b'\n')
    dev.sh('mkdir -p /tmp/sdrpp-bench && cat > /tmp/sdrpp-bench/bench.sh', data=script)
    out = '/tmp/sdrpp-bench/%s.out' % args.label
    env = 'BENCH_SKIP_IDLE=1' + (' BENCH_PERF=1' if args.perf else '')
    # nohup no aparelho: a medicao sobrevive a uma queda do SSH.
    dev.sh('cd /tmp/sdrpp-bench && setsid nohup sh -c \'%s bash bench.sh %s "%s" %s %d; echo __FIM__\' '
           '> %s 2>&1 < /dev/null &' % (env, exp, launcher, args.label, args.dur, out))
    deadline = time.time() + args.dur + 240
    time.sleep(args.dur)
    text = ''
    while time.time() < deadline:
        text = dev.sh('cat ' + out, check=False)
        if '__FIM__' in text:
            break
        time.sleep(10)
    keep = Path(args.keep or tempfile.gettempdir()) / ('bench-%s-%s.txt' % (name, args.label))
    keep.write_text(text, encoding='utf-8')
    print('log completo: %s' % keep)
    if '__FIM__' not in text:
        sys.exit('a medicao nao terminou (rede?). No aparelho: ' + out)
    record(args, text, conf_hash=conf_hash)
    if args.perf:
        print('\n'.join(l for l in ANSI.sub('', text).splitlines() if re.match(r'\s+[\d.]+%', l))[:1500])


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    for cmd in ('run', 'record', 'compare'):
        p = sub.add_parser(cmd)
        p.add_argument('--device', required=True, choices=sorted(LAUNCHER))
        if cmd != 'compare':
            p.add_argument('--label', required=True)
            p.add_argument('--notes', default='')
    r = sub.choices['run']
    r.add_argument('--dur', type=int, default=180)
    r.add_argument('--perf', action='store_true')
    r.add_argument('--no-deploy', action='store_true')
    r.add_argument('--allow-no-sdr', action='store_true')
    r.add_argument('--keep', help='pasta para o log completo')
    sub.choices['record'].add_argument('--log', required=True)
    sub.choices['record'].add_argument('--commit', default='')
    sub.choices['compare'].add_argument('--last', type=int, default=12)
    args = ap.parse_args()
    if getattr(args, 'label', None) and not re.fullmatch(r'[A-Za-z0-9._-]+', args.label):
        sys.exit('rotulo: use so letras, numeros, ponto, _ e -')
    if args.cmd == 'run':
        run(args)
    elif args.cmd == 'record':
        record(args, Path(args.log).read_text(encoding='utf-8', errors='replace'), commit=args.commit)
    else:
        compare(args)


if __name__ == '__main__':
    main()
