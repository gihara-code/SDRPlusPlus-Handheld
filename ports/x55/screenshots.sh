#!/usr/bin/env bash
# Layout check: renders every handheld screen of the packaged ARM64 binary at
# the port's screen size (X55 1280x720 at 100% and 150% UI scale; R35S/R36S
# 640x480 at 100% and 125%) with Xvfb/llvmpipe, in advanced menu mode (every
# row present), with a simulated RDS station. Invoked inside the ARM64
# builder after packaging.
set -euo pipefail
PORT=/out/package/sdrpp-${SDRPP_PORT:-x55}
OUT=/out/screenshots
RESOLUTION="$(python3 -c 'import json,sys; s=json.load(open(sys.argv[1]))["windowSize"]; print("%dx%d" % (s["w"], s["h"]))' "$PORT/config.default.json")"
SCREENS=(main quick menu bands radio memories scanner source audio display settings exit biast spectrum devices audiodevices mouse)
SCALES=(1.0 1.5)
PERCENT=(100 150)
if [[ "${RESOLUTION%x*}" -lt 960 ]]; then
    SCALES=(1.0 1.25)
    PERCENT=(100 125)
fi

command -v import >/dev/null || { echo 'FAIL: ImageMagick import is required'; exit 1; }
rm -rf "$OUT"
mkdir -p "$OUT"
CONF="$(mktemp -d)"
APP_PID=
XVFB_PID=
cleanup() {
    if [[ -n "$APP_PID" ]]; then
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

Xvfb :98 -screen 0 "${RESOLUTION}x24" -nolisten tcp > "$OUT/xvfb.log" 2>&1 &
XVFB_PID=$!
sleep 2
kill -0 "$XVFB_PID"
cd "$PORT"

for index in "${!SCALES[@]}"; do
    scale="${SCALES[$index]}"
    for screen in "${SCREENS[@]}"; do
        find "$CONF" -mindepth 1 -delete
        python3 - "$PORT/config.default.json" "$CONF/config.json" "$scale" <<'PY'
import json
import sys
data = json.load(open(sys.argv[1]))
data['handheldFontScale'] = float(sys.argv[3])
data['handheldBasicMode'] = False
json.dump(data, open(sys.argv[2], 'w'), indent=4)
PY
        name="${screen}-${PERCENT[$index]}"
        log="$OUT/$name.log"
        env DISPLAY=:98 LIBGL_ALWAYS_SOFTWARE=1 GALLIUM_DRIVER=llvmpipe SDRPP_HANDHELD_SCREEN="$screen" \
            SDRPP_HANDHELD_FAKE_RDS="RADIO XYZ|Tocando agora: Canção do Coração - Música Popular Brasileira" \
            stdbuf -oL -eL ./sdrpp.aarch64 -r "$CONF" --handheld-only > "$log" 2>&1 &
        APP_PID=$!
        for _ in $(seq 90); do
            grep -q 'Ready\.' "$log" && break
            kill -0 "$APP_PID" 2>/dev/null || break
            sleep 1
        done
        # Let the startup notices expire and a few frames render.
        sleep 7
        if ! kill -0 "$APP_PID" 2>/dev/null; then
            cat "$log"
            echo "FAIL: $name exited"
            exit 1
        fi
        DISPLAY=:98 import -window root "$OUT/$name.png"
        kill -TERM "$APP_PID"
        sleep 1
        kill -KILL "$APP_PID" 2>/dev/null || true
        wait "$APP_PID" 2>/dev/null || true
        APP_PID=
        echo "captured $name"
    done
done
echo "PASS: $(ls "$OUT"/*.png | wc -l) screenshots in $OUT"
