#!/bin/bash
# Local experimental SDR++ port for R35S / R36S (RK3326) / ROCKNIX.
GAMEDIR="$(cd -- "$(dirname -- "$(readlink -f -- "$0")")" && pwd)/sdrpp-r36s"
for candidate in /opt/system/Tools/PortMaster /opt/tools/PortMaster \
    "${XDG_DATA_HOME:-$HOME/.local/share}/PortMaster" \
    "$(dirname "$GAMEDIR")/PortMaster" /roms/ports/PortMaster; do
    if [ -f "$candidate/control.txt" ]; then
        controlfolder="$candidate"
        break
    fi
done
if [ -z "$controlfolder" ]; then
    echo "PortMaster control.txt not found"
    exit 1
fi
source "$controlfolder/control.txt"
[ ! -f "$controlfolder/mod_${CFW_NAME}.txt" ] || source "$controlfolder/mod_${CFW_NAME}.txt"
get_controls

cd "$GAMEDIR" || exit 1
exec > >(tee "$GAMEDIR/log.txt") 2>&1
mkdir -p conf || exit 1
if [ ! -f conf/config.json ]; then
    cp config.default.json conf/config.json || exit 1
fi
# New dongles start at 1.024 MS/s: the RK3326 is too slow for 2.4 MS/s.
if [ ! -f conf/rtl_sdr_config.json ]; then
    cp rtl_sdr_config.default.json conf/rtl_sdr_config.json || exit 1
fi
chmod +x sdrpp.aarch64 run-app.sh
# SDR++ reads the pad through GLFW, which ignores SDL's mapping variables:
# hand it the mapping PortMaster generated for this device.
if [ -n "$SDL_GAMECONTROLLERCONFIG_FILE" ] && [ -f "$SDL_GAMECONTROLLERCONFIG_FILE" ]; then
    cp "$SDL_GAMECONTROLLERCONFIG_FILE" conf/gamecontrollerdb.txt
elif [ -n "$sdl_controllerconfig" ]; then
    printf '%s\n' "$sdl_controllerconfig" > conf/gamecontrollerdb.txt
fi

# The R35S and most R36S have 640x480 panels, but clones differ: use the size
# PortMaster detected, then the framebuffer's mode.
resolution=
resolution_source=
if [ -n "$DISPLAY_WIDTH" ] && [ -n "$DISPLAY_HEIGHT" ]; then
    resolution="${DISPLAY_WIDTH}x${DISPLAY_HEIGHT}"
    resolution_source=PortMaster
elif [ -r /sys/class/graphics/fb0/modes ]; then
    mode="$(head -n 1 /sys/class/graphics/fb0/modes)"
    mode="${mode#*:}"
    mode="${mode%%[!0-9x]*}"
    case "$mode" in
        [0-9]*x[0-9]*) resolution="$mode"; resolution_source=framebuffer ;;
    esac
fi
if [ -z "$resolution" ]; then
    resolution=640x480
    resolution_source=default
fi
echo "SDR++ R3xS: display ${resolution} (${resolution_source})"

weston_dir=/tmp/weston
weston_runtime=weston_pkg_0.2
WESTON_MODE="headless noop kiosk crusty_glx_gl4es"
[ ! -f graphics.cfg ] || source ./graphics.cfg
read -r -a weston_options <<< "$WESTON_MODE"

# SDR++ reads the gamepad natively. Set GPTK_PROFILE=fallback in controls.cfg
# only on firmwares where it does not (see README).
GPTK_PROFILE=native
[ ! -f controls.cfg ] || source ./controls.cfg
case "$GPTK_PROFILE" in
    fallback) gptk_file=sdrpp-fallback.gptk ;;
    *) gptk_file=sdrpp.gptk ;;
esac

if [ ! -f "$controlfolder/libs/$weston_runtime.squashfs" ]; then
    $ESUDO "$controlfolder/harbourmaster" --quiet --no-check \
        runtime_check "$weston_runtime.squashfs" || exit 1
fi
$ESUDO mkdir -p "$weston_dir" || exit 1
mounted_here=0
if ! mountpoint -q "$weston_dir"; then
    $ESUDO mount "$controlfolder/libs/$weston_runtime.squashfs" "$weston_dir" || exit 1
    mounted_here=1
fi
cleanup() {
    $ESUDO "$weston_dir/westonwrap.sh" cleanup
    if [[ "$mounted_here" == 1 && "$PM_CAN_MOUNT" != N ]]; then
        $ESUDO umount "$weston_dir"
    fi
    pm_finish
}
trap cleanup EXIT

pm_platform_helper "$GAMEDIR/sdrpp.aarch64"
$GPTOKEYB "sdrpp.aarch64" -c "$GAMEDIR/$gptk_file" &

# No mouse on this port: the OS cursor stays hidden.
$ESUDO env CRUSTY_RESOLUTION="$resolution" CRUSTY_SHOW_CURSOR=0 \
    LIBGL_ES=2 LIBGL_GL=21 LIBGL_NOHIGHP=1 LIBGL_NOBANNER=1 \
    "$weston_dir/westonwrap.sh" "${weston_options[@]}" \
    "$GAMEDIR/run-app.sh"
exit $?
