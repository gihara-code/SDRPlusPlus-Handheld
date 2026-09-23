#!/usr/bin/env python3
"""Exercise the launcher in a temporary fake PortMaster, without mounts or hardware."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent


def write(path, text):
    path.write_text(text)
    path.chmod(0o755)


with tempfile.TemporaryDirectory(prefix='sdrpp-launcher-') as temp:
    root = Path(temp)
    ports = root / 'ports with spaces'
    port = ports / 'sdrpp-x55'
    control = ports / 'PortMaster'
    (control / 'libs').mkdir(parents=True)
    port.mkdir()
    (root / 'bin').mkdir()
    (root / 'noisybin').mkdir()
    for name in ('SDR++ X55.sh',):
        shutil.copy2(HERE / name, ports / name)
    for name in ('run-app.sh', 'sdrpp.gptk'):
        shutil.copy2(HERE / name, port / name)
    shutil.copy2(HERE / 'config.json', port / 'config.default.json')
    (control / 'libs/weston_pkg_0.2.squashfs').touch()
    (control / 'control.txt').write_text('''
ESUDO="$FIXTURE_ROOT/bin/esudo"
GPTOKEYB="$FIXTURE_ROOT/bin/gptokeyb"
CFW_NAME=ROCKNIX
PM_CAN_MOUNT=Y
get_controls() { :; }
pm_platform_helper() { test -f "$1"; }
pm_finish() { echo finished >> "$FIXTURE_ROOT/cleanup.txt"; }
''')
    write(root / 'bin/gptokeyb', '#!/bin/sh\nexit 0\n')
    write(root / 'bin/mountpoint', '#!/bin/sh\nexit 1\n')
    write(root / 'bin/westonwrap', '''#!/bin/bash
shift 4
# Simulate Westonpack/Crusty contaminating stdout from helper processes loaded
# after the wrapper starts. run-app.sh must not use these external helpers.
export PATH="$FIXTURE_ROOT/noisybin:$PATH"
exec "$@"
''')
    for helper in ('dirname', 'readlink'):
        write(root / 'noisybin' / helper, '''#!/bin/bash
echo "Crusty initialization noise from %s"
exec /usr/bin/%s "$@"
''' % (helper, helper))
    write(root / 'bin/esudo', '''#!/usr/bin/env python3
import os,sys
args=sys.argv[1:]
if args[0] in ('mkdir','mount','umount') or args[-1]=='cleanup':
    sys.exit(0)
args=[os.environ['FIXTURE_ROOT']+'/bin/westonwrap' if a=='/tmp/weston/westonwrap.sh' else a for a in args]
os.execvp(args[0],args)
''')
    write(port / 'sdrpp.aarch64', '''#!/usr/bin/env python3
import json,os,sys
from pathlib import Path
Path(os.environ['FIXTURE_ROOT']+'/invocation.json').write_text(json.dumps({'cwd':os.getcwd(),'args':sys.argv[1:],'resolution':os.environ['CRUSTY_RESOLUTION'],'audio_buffer_ms':os.environ['SDRPP_AUDIO_BUFFER_MS']}))
sys.exit(7)
''')
    env = dict(os.environ, FIXTURE_ROOT=str(root), PATH=str(root / 'bin') + ':' + os.environ['PATH'])
    def launch():
        result = subprocess.run(['bash', str(ports / 'SDR++ X55.sh')], cwd='/', env=env,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=15)
        assert result.returncode == 7, result.stdout
        invocation = json.loads((root / 'invocation.json').read_text())
        assert invocation == {'cwd': str(port), 'args': ['-r', str(port / 'conf'), '--handheld', '--autostart'], 'resolution': '1280x720', 'audio_buffer_ms': '50'}, invocation
    launch()
    config = port / 'conf/config.json'
    data = json.loads(config.read_text())
    assert data['source'] == 'RTL-SDR'
    assert data['handheldUI'] is True
    data['frequency'] = 145500000
    config.write_text(json.dumps(data))
    launch()
    assert json.loads(config.read_text())['frequency'] == 145500000
    assert (root / 'cleanup.txt').read_text().splitlines() == ['finished', 'finished']
print('PASS: first-run config, preserved settings, paths with spaces, working directory, exit status, cleanup')
