#!/usr/bin/env python3
"""Exercise the R35S/R36S launcher in a temporary fake PortMaster, without mounts or hardware."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
LAUNCHER = 'SDR++ R35S-R36S.sh'


def write(path, text):
    path.write_text(text)
    path.chmod(0o755)


with tempfile.TemporaryDirectory(prefix='sdrpp-launcher-') as temp:
    root = Path(temp)
    ports = root / 'ports with spaces'
    port = ports / 'sdrpp-r36s'
    control = ports / 'PortMaster'
    (control / 'libs').mkdir(parents=True)
    port.mkdir()
    (root / 'bin').mkdir()
    (root / 'noisybin').mkdir()
    shutil.copy2(HERE / LAUNCHER, ports / LAUNCHER)
    for name in ('run-app.sh', 'sdrpp.gptk', 'sdrpp-fallback.gptk'):
        shutil.copy2(HERE / name, port / name)
    shutil.copy2(HERE / 'config.json', port / 'config.default.json')
    shutil.copy2(HERE / 'rtl_sdr_config.json', port / 'rtl_sdr_config.default.json')
    (control / 'libs/weston_pkg_0.2.squashfs').touch()
    # DISPLAY_WIDTH/HEIGHT come from PortMaster's device info; the fixture
    # lets each run choose them.
    (control / 'control.txt').write_text('''
ESUDO="$FIXTURE_ROOT/bin/esudo"
GPTOKEYB="$FIXTURE_ROOT/bin/gptokeyb"
CFW_NAME=ROCKNIX
PM_CAN_MOUNT=Y
[ -z "$FIXTURE_WIDTH" ] || DISPLAY_WIDTH="$FIXTURE_WIDTH"
[ -z "$FIXTURE_HEIGHT" ] || DISPLAY_HEIGHT="$FIXTURE_HEIGHT"
get_controls() {
  export SDL_GAMECONTROLLERCONFIG_FILE="$FIXTURE_ROOT/gamecontrollerdb.txt"
  sdl_controllerconfig="$(< "$SDL_GAMECONTROLLERCONFIG_FILE")"
}
pm_platform_helper() { test -f "$1"; }
pm_finish() { echo finished >> "$FIXTURE_ROOT/cleanup.txt"; }
''')
    write(root / 'bin/gptokeyb', '#!/bin/sh\nprintf "%s\\n" "$@" > "$FIXTURE_ROOT/gptokeyb.txt"\nexit 0\n')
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
Path(os.environ['FIXTURE_ROOT']+'/invocation.json').write_text(json.dumps({'cwd':os.getcwd(),'args':sys.argv[1:],'resolution':os.environ['CRUSTY_RESOLUTION'],'cursor':os.environ['CRUSTY_SHOW_CURSOR'],'audio_buffer_ms':os.environ['SDRPP_AUDIO_BUFFER_MS'],'audio_fifo_ms':os.environ['SDRPP_AUDIO_FIFO_MS']}))
sys.exit(7)
''')
    mapping = '19000000010000000100000000010000,retrogame_joypad,a:b1,rightx:a2,platform:Linux,\n'
    (root / 'gamecontrollerdb.txt').write_text(mapping)
    base_env = dict(os.environ, FIXTURE_ROOT=str(root), PATH=str(root / 'bin') + ':' + os.environ['PATH'])
    for name in ('DISPLAY_WIDTH', 'DISPLAY_HEIGHT'):
        base_env.pop(name, None)
    runs = 0

    def launch(gptk='sdrpp.gptk', width='640', height='480', resolution='640x480', source='PortMaster'):
        global runs
        env = dict(base_env, FIXTURE_WIDTH=width, FIXTURE_HEIGHT=height)
        result = subprocess.run(['bash', str(ports / LAUNCHER)], cwd='/', env=env,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=15)
        runs += 1
        assert result.returncode == 7, result.stdout
        # The detected size and where it came from reach log.txt.
        assert 'SDR++ R3xS: display %s (%s)' % (resolution, source) in (port / 'log.txt').read_text()
        invocation = json.loads((root / 'invocation.json').read_text())
        assert invocation == {'cwd': str(port), 'args': ['-r', str(port / 'conf'), '--autostart', '--handheld-only'],
                              'resolution': resolution, 'cursor': '0', 'audio_buffer_ms': '40', 'audio_fifo_ms': '200'}, invocation
        # GLFW gets the SDL mapping PortMaster generated.
        assert (port / 'conf/gamecontrollerdb.txt').read_text() == mapping
        gptokeyb_args = (root / 'gptokeyb.txt').read_text().splitlines()
        assert gptokeyb_args == ['sdrpp.aarch64', '-c', str(port / gptk)], gptokeyb_args

    launch()
    config = port / 'conf/config.json'
    data = json.loads(config.read_text())
    assert data['source'] == 'RTL-SDR'
    assert data['handheldUI'] is True and 'handheldOnly' not in data
    assert data['streams']['Radio']['volume'] == 1.0
    # FM in mono: the RK3326 cannot decode stereo in real time.
    assert data['handheldFmStereo'] is False
    assert data['windowSize'] == {'w': 640, 'h': 480} and data['maxFrameRate'] == 30
    # New dongles start at 1.024 MS/s.
    rtl = port / 'conf/rtl_sdr_config.json'
    assert json.loads(rtl.read_text())['defaultSampleRate'] == 1024000
    # Settings survive later starts.
    data['frequency'] = 145500000
    config.write_text(json.dumps(data))
    rtl.write_text(json.dumps({'devices': {'dongle': {'sampleRate': 2048000}}, 'device': 'dongle'}))
    launch()
    assert json.loads(config.read_text())['frequency'] == 145500000
    assert json.loads(rtl.read_text())['devices']['dongle']['sampleRate'] == 2048000
    # Square clones: the panel size PortMaster reports wins.
    launch(width='720', height='720', resolution='720x720')
    # Without PortMaster's size (and no framebuffer here): 640x480.
    if not os.access('/sys/class/graphics/fb0/modes', os.R_OK):
        launch(width='', height='', resolution='640x480', source='default')
    (port / 'controls.cfg').write_text('GPTK_PROFILE=fallback\n')
    launch('sdrpp-fallback.gptk')
    assert (root / 'cleanup.txt').read_text().splitlines() == ['finished'] * runs
print('PASS: R35S/R36S launcher: display size from PortMaster, first-run config and RTL-SDR rate, preserved settings, gamepad mapping, gptk profiles, hidden cursor, paths with spaces, exit status, cleanup')
