#!/bin/bash
# Relative resource paths stay valid even when the port moves between SD cards.
set -e

# Westonpack injects Crusty through LD_PRELOAD.  Its initialization messages
# are written to stdout for every spawned process, so command substitutions
# involving tools such as dirname/readlink would corrupt the resulting path.
# The launcher passes this script by absolute path; bash parameter expansion
# obtains its directory without starting another process.
APPDIR="${BASH_SOURCE[0]%/*}"
case "$APPDIR" in
    /*) ;;
    *) APPDIR="$PWD/$APPDIR" ;;
esac
cd -- "$APPDIR"

# The RK3326 delivers DSP blocks with more jitter than the X55's RK3566: a
# 200 ms FIFO in front of 40 ms ALSA periods absorbs it instead of playing
# silence (clicks). Both stay overridable for diagnostics.
export SDRPP_AUDIO_BUFFER_MS="${SDRPP_AUDIO_BUFFER_MS:-40}"
export SDRPP_AUDIO_FIFO_MS="${SDRPP_AUDIO_FIFO_MS:-200}"

# Handheld interface only, as on every port: no desktop UI; R3 turns the
# virtual mouse on and off.
exec "$APPDIR/sdrpp.aarch64" -r "$APPDIR/conf" --autostart --handheld-only "$@"
