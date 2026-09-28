#!/usr/bin/env bash
# Tests the actual packaged ARM64 binary with software rendering and no USB/audio hardware.
# SDRPP_PORT picks the package (x55 by default); the screen size comes from
# its default config.
set -euo pipefail
PORT=/out/package/sdrpp-${SDRPP_PORT:-x55}
RESOLUTION="$(python3 -c 'import json,sys; s=json.load(open(sys.argv[1]))["windowSize"]; print("%dx%d" % (s["w"], s["h"]))' "$PORT/config.default.json")"
rm -f /out/smoke-result.json
CONF="$(mktemp -d)"
APP_PID=
XVFB_PID=
cleanup() {
    if [[ -n "$APP_PID" ]]; then
        kill -TERM "$APP_PID" 2>/dev/null || true
        sleep 1
        kill -KILL "$APP_PID" 2>/dev/null || true
        wait "$APP_PID" 2>/dev/null || true
    fi
    if [[ -n "$XVFB_PID" ]]; then
        kill "$XVFB_PID" 2>/dev/null || true
        wait "$XVFB_PID" 2>/dev/null || true
    fi
    rm -rf "$CONF"
}
trap cleanup EXIT
cp "$PORT/config.default.json" "$CONF/config.json"
Xvfb :99 -screen 0 "${RESOLUTION}x24" -nolisten tcp > /out/xvfb.log 2>&1 &
XVFB_PID=$!
sleep 2
kill -0 "$XVFB_PID"
cd "$PORT"
env DISPLAY=:99 LIBGL_ALWAYS_SOFTWARE=1 GALLIUM_DRIVER=llvmpipe \
    stdbuf -oL -eL ./sdrpp.aarch64 -r "$CONF" > /out/smoke.log 2>&1 &
APP_PID=$!
sleep 25
if ! kill -0 "$APP_PID" 2>/dev/null; then
    cat /out/smoke.log
    echo 'FAIL: SDR++ exited during startup'
    exit 1
fi
if command -v import >/dev/null; then
    DISPLAY=:99 import -window root /out/screenshot.png
elif command -v xwd >/dev/null; then
    xwd -display :99 -root -silent -out /out/screenshot.xwd
fi
# Flush buffered logs before examining them.
kill -TERM "$APP_PID"
sleep 2
kill -KILL "$APP_PID" 2>/dev/null || true
wait "$APP_PID" 2>/dev/null || true
APP_PID=
# The compatibility frontend must remain reachable even though the X55 config
# defaults to handheld mode; handheld-only ports must ignore --desktop.
env DISPLAY=:99 LIBGL_ALWAYS_SOFTWARE=1 GALLIUM_DRIVER=llvmpipe \
    stdbuf -oL -eL ./sdrpp.aarch64 -r "$CONF" --desktop > /out/desktop-smoke.log 2>&1 &
APP_PID=$!
sleep 10
if ! kill -0 "$APP_PID" 2>/dev/null; then
    cat /out/desktop-smoke.log
    echo 'FAIL: classic desktop UI exited during startup'
    exit 1
fi
kill -TERM "$APP_PID"
sleep 2
kill -KILL "$APP_PID" 2>/dev/null || true
wait "$APP_PID" 2>/dev/null || true
APP_PID=
# A missing display must report failure, rather than continuing without ImGui.
set +e
env DISPLAY= WAYLAND_DISPLAY= timeout 15 ./sdrpp.aarch64 -r "$CONF" > /out/no-display.log 2>&1
no_display_status=$?
set -e
test "$no_display_status" -eq 1
python3 - "$PORT/config.default.json" "$RESOLUTION" <<'PY'
import json
from pathlib import Path
import re
import sys
config = json.load(open(sys.argv[1]))
width, height = map(int, sys.argv[2].split('x'))
handheld_only = config.get('handheldOnly', False)
log = Path('/out/smoke.log').read_text(errors='replace')
desktop_log = Path('/out/desktop-smoke.log').read_text(errors='replace')
assert 'Using OpenGL' in log, 'No GL context in log'
for module in ('rtl_sdr_source', 'radio', 'audio_sink', 'frequency_manager'):
    assert re.search(r'Loading [^\n]*[/\\]' + module + r'\.so', log), 'Missing module: ' + module
assert not re.search(r"Couldn't load|Failed to load|undefined symbol|Error loading|Could not create a supported", log, re.I), log
assert 'Ready.' in log, 'GUI did not finish initialization'
assert 'Handheld UI: ON' in log, 'Handheld frontend was not selected'
if handheld_only:
    assert 'Handheld UI: ON (handheld only' in log, 'Handheld-only mode not active'
    assert 'Ready.' in desktop_log and 'Handheld UI: ON (handheld only' in desktop_log, '--desktop must not leave a handheld-only port'
else:
    assert 'Ready.' in desktop_log and 'Handheld UI: OFF' in desktop_log, 'Desktop frontend override failed'
layout = 'compact' if width < 960 else 'wide'
assert re.search(r'Handheld display: %dx%d, framebuffer scale [0-9.]+, %s layout' % (width, height, layout), log), 'Display size or layout not logged'
if config.get('maxFrameRate', 0) > 0:
    assert 'Frame rate limited to %d fps' % config['maxFrameRate'] in log, 'Frame rate limit not applied'
assert 'No audio output device available' in log, 'Empty audio device case was not exercised'
result = {
    'status': 'passed', 'architecture': 'aarch64', 'resolution': [width, height],
    'renderer': 'Xvfb / llvmpipe', 'startup_seconds': 25,
    'checks': ['process remained alive', 'GL context', 'handheld UI ready',
               'handheld-only: --desktop ignored' if handheld_only else 'desktop UI override ready',
               '%s layout at %dx%d logged' % (layout, width, height), 'four module libraries loaded',
               'no audio device handled', 'missing display exits with code 1'],
    'device_tested': False, 'usb_reception_tested': False, 'audio_playback_tested': False,
}
Path('/out/smoke-result.json').write_text(json.dumps(result, indent=2) + '\n')
print(json.dumps(result, indent=2))
PY
