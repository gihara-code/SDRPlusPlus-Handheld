#!/bin/bash
# Local experimental SDR++ port for Powkiddy X55 / ROCKNIX.
GAMEDIR="$(cd -- "$(dirname -- "$(readlink -f -- "$0")")" && pwd)/sdrpp-x55"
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
# One-time migration to 0.6: earlier launchers forced --handheld, so a config
# may hold handheldUI=false (filled in by SDR++) without the user choosing it.
# From now on the saved choice is respected.
if [ ! -f conf/.frontend-0.6 ]; then
    if grep -q '"handheldUI"' conf/config.json; then
        sed -i 's/"handheldUI": *false/"handheldUI": true/' conf/config.json
    else
        sed -i '1s/^{$/{ "handheldUI": true,/' conf/config.json
    fi
    touch conf/.frontend-0.6
fi
chmod +x sdrpp.aarch64 run-app.sh
# SDR++ reads the pad through GLFW, which ignores SDL's mapping variables:
# hand it the mapping PortMaster generated for this device.
if [ -n "$SDL_GAMECONTROLLERCONFIG_FILE" ] && [ -f "$SDL_GAMECONTROLLERCONFIG_FILE" ]; then
    cp "$SDL_GAMECONTROLLERCONFIG_FILE" conf/gamecontrollerdb.txt
elif [ -n "$sdl_controllerconfig" ]; then
    printf '%s\n' "$sdl_controllerconfig" > conf/gamecontrollerdb.txt
fi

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

$ESUDO env CRUSTY_RESOLUTION=1280x720 CRUSTY_SHOW_CURSOR=1 \
    LIBGL_ES=2 LIBGL_GL=21 LIBGL_NOHIGHP=1 LIBGL_NOBANNER=1 \
    "$weston_dir/westonwrap.sh" "${weston_options[@]}" \
    "$GAMEDIR/run-app.sh"
exit $?
