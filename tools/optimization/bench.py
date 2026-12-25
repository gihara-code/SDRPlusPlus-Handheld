#!/usr/bin/env python3
"""Benchmark em aparelho e registro em docs/optimization/results.csv.

  bench.py run     --device x55 --label L [--dur 180] [--perf] [--no-deploy] [--allow-no-sdr]
  bench.py record  --device x55 --label L --log saida-do-bench.sh.txt
  bench.py compare --device x55
  bench.py run     ... [--threads] [--mode am]      estatisticas por thread; modo de recepcao so na medicao
  bench.py profile-install --device r36s            cria "SDR++ R36S PERFIL.sh" (mede sem rede, com o radio)
  bench.py profile-fetch   --device r36s            busca os perfis gravados e resume

A saida e curta de proposito: o log completo fica em --keep (pasta temporaria do PC).
'run' so escreve em sdrpp-<device>-exp e "SDR++ <DEVICE> EXP.sh" no aparelho.
"""
import argparse, csv, datetime, json, os, re, subprocess, sys, tempfile, time
from pathlib import Path

import threadstat

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
BUILD = REPO.parent / 'SDRPlusPlus-Handheld-build'
CSV = REPO / 'docs' / 'optimization' / 'results.csv'
FIELDS = ['date', 'device', 'label', 'commit', 'conf_hash', 'duration_s', 'startup_s', 'fps', 'cpu_pct',
          'system_pct', 'underruns_min', 'rss_mb', 'max_cpu_c', 'valid', 'notes']
LAUNCHER = {'x55': 'SDR++ X55 Wayland.sh', 'r36s': 'SDR++ R36S Wayland.sh', 'airx': 'SDR++ Air X Wayland.sh',
            'rg35xxh': 'SDR++ RG35XX H Wayland.sh'}
EXP_NAME = {'x55': 'X55', 'r36s': 'R36S', 'airx': 'AirX', 'rg35xxh': 'RG35XXH'}
PORTS = '/storage/roms/ports'
# RadioModule::DemodID
MODES = {'nfm': 0, 'wfm': 1, 'am': 2, 'usb': 4, 'cw': 5, 'lsb': 6}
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
    def _args(host):
        # BENCH_HOSTKEY_ALIAS: mesmo aparelho num IP novo; a chave e conferida contra o endereco ja conhecido
        alias = os.environ.get('BENCH_HOSTKEY_ALIAS')
        extra = ['-o', 'HostKeyAlias=' + alias] if alias else []
        return ['ssh', '-o', 'BatchMode=yes', '-o', 'ConnectTimeout=20'] + extra + ['root@' + host]

    @staticmethod
    def _ssh(host, command, **kw):
        kw.setdefault('capture_output', True)
        return subprocess.run(Device._args(host) + [command], **kw)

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
    put = subprocess.run(Device._args(dev.host) + ['tar -xf - -C ' + exp], stdin=tar.stdout)
    if tar.wait() or put.returncode:
        sys.exit('falha ao copiar o pacote')
    text = (package / LAUNCHER[name]).read_text(encoding='utf-8')
    text = text.replace('sdrpp-' + name, 'sdrpp-%s-exp' % name)
    dev.sh('cat > "%s" && chmod +x "%s"' % (launcher, launcher), data=text.encode())


def export_lines(args):
    """Regras do experimento como 'export' de shell (vao para o app e para o coletor)."""
    pairs = [('PIN', args.pin), ('PRIO', args.prio)] + [tuple(e.split('=', 1)) for e in args.env]
    for key, value in pairs:
        if value and (not re.fullmatch(r'[A-Z_]+', key) or "'" in value):
            sys.exit('variavel invalida: %s=%s' % (key, value))
    return ''.join("export %s='%s'\n" % (k, v) for k, v in pairs if v)


def push(dev, source, target):
    dev.sh('mkdir -p "$(dirname "%s")" && cat > "%s"' % (target, target),
           data=source.read_bytes().replace(b'\r\n', b'\n'))


PROFILE_LAUNCHER = """#!/bin/bash
# Abre a versao EXP e grava estatisticas por thread em %(exp)s/perfil (sem precisar de rede).
# Troque para o modo desejado no primeiro minuto e deixe por mais 2 min. Saia pelo menu do app.
P=%(exp)s
mkdir -p $P/perfil
F=$P/perfil/$(date +%%Y%%m%%d-%%H%%M%%S)
%(exports)s(PERF=1 bash $P/threadstat.sh $F.txt 120 2 60; cp $P/conf/radio_config.json $F.radio.json) > /dev/null 2>&1 &
"%(launcher)s"
cp $P/log.txt $F.log
"""


def profile_install(args):
    name = args.device
    exp = '%s/sdrpp-%s-exp' % (PORTS, name)
    launcher = '%s/SDR++ %s EXP.sh' % (PORTS, EXP_NAME[name])
    profile = '%s/SDR++ %s PERFIL.sh' % (PORTS, EXP_NAME[name])
    dev = Device(name)
    if dev.sh('pidof sdrpp.aarch64 || true').strip():
        sys.exit('ja existe um sdrpp rodando no aparelho: feche antes')
    deploy(dev, name, exp, launcher)
    push(dev, HERE / 'threadstat.sh', exp + '/threadstat.sh')
    dev.sh('cat > "%s" && chmod +x "%s"' % (profile, profile),
           data=(PROFILE_LAUNCHER % {'exp': exp, 'launcher': launcher, 'exports': export_lines(args)}).encode())
    print('instalado: ' + profile)


def profile_fetch(args):
    folder = '%s/sdrpp-%s-exp/perfil' % (PORTS, args.device)
    dev = Device(args.device)
    local = BUILD / 'perfil' / args.device
    local.mkdir(parents=True, exist_ok=True)
    names = dev.sh('ls %s 2>/dev/null || true' % folder).split()
    for n in names:
        (local / n).write_bytes(dev.sh('cat %s/%s' % (folder, n)).encode('utf-8'))
    for n in sorted(x for x in names if x.endswith('.txt')):
        print('=== ' + n)
        threadstat.summarize(local / n, 14)
    if not names:
        print('nenhum perfil gravado no aparelho')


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
    if (args.pin or args.prio) and not args.threads:
        sys.exit('--pin e --prio precisam de --threads')
    if args.threads:
        push(dev, HERE / 'threadstat.sh', '/tmp/sdrpp-bench/threadstat.sh')
        env += ' BENCH_THREADS=1'
    # O sed tem aspas: vai num arquivo para nao atravessar tres niveis de shell.
    exports = ''
    if args.mode:
        sed = 's/"selectedDemodId": *[0-9]*/"selectedDemodId": %d/' % MODES[args.mode]
        if args.mode == 'wfm':
            sed += '; s/"stereo": *[a-z]*/"stereo": true/; s/"rds": *[a-z]*/"rds": true/'
        exports = "export BENCH_RADIO_SED='%s'\n" % sed
    exports += export_lines(args)
    dev.sh('cat > /tmp/sdrpp-bench/env.sh', data=exports.encode())
    # nohup no aparelho: a medicao sobrevive a uma queda do SSH.
    dev.sh('cd /tmp/sdrpp-bench && setsid nohup sh -c \'. ./env.sh; %s bash bench.sh %s "%s" %s %d; echo __FIM__\' '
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
    variant = ['modo=' + args.mode if args.mode else '', 'threads' if args.threads else '',
               'pin=' + args.pin if args.pin else '', 'prio=' + args.prio if args.prio else ''] + args.env
    record(args, text, conf_hash=conf_hash, extra=' '.join(x for x in variant if x))
    if args.threads and '=== threads' in text:
        block = text.split('=== threads', 1)[1].split('=== fim threads', 1)[0]
        detail = keep.with_suffix('.threads.txt')
        detail.write_text(block, encoding='utf-8')
        threadstat.summarize(detail, 20)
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
    r.add_argument('--threads', action='store_true')
    r.add_argument('--mode', choices=sorted(MODES))
    for cmd in ('profile-install', 'profile-fetch'):
        sub.add_parser(cmd).add_argument('--device', required=True, choices=sorted(LAUNCHER))
    for p in (r, sub.choices['profile-install']):
        p.add_argument('--pin', default='', help='ex.: "BroadcastFM=3;*=0-2"')
        p.add_argument('--prio', default='', help='ex.: "audio-cb=rr:20"')
        p.add_argument('--env', action='append', default=[], help='ex.: SDRPP_AUDIO_FIFO_MS=300')
    args = ap.parse_args()
    if getattr(args, 'label', None) and not re.fullmatch(r'[A-Za-z0-9._-]+', args.label):
        sys.exit('rotulo: use so letras, numeros, ponto, _ e -')
    if args.cmd == 'run':
        run(args)
    elif args.cmd == 'record':
        record(args, Path(args.log).read_text(encoding='utf-8', errors='replace'), commit=args.commit)
    elif args.cmd == 'compare':
        compare(args)
    elif args.cmd == 'profile-install':
        profile_install(args)
    else:
        profile_fetch(args)


if __name__ == '__main__':
    main()
