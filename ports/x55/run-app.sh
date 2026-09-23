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

# The RK3566 occasionally misses RtAudio's minimum-latency deadlines while
# processing the RTL-SDR Blog V4 at 2.4 MS/s.  A larger ALSA period trades a
# little latency for stable playback.  Keep it overridable for diagnostics.
export SDRPP_AUDIO_BUFFER_MS="${SDRPP_AUDIO_BUFFER_MS:-50}"

# The frontend comes from conf/config.json (handheldUI, true on first run) so
# that switching to the desktop UI survives a restart. --handheld/--desktop
# still override it for a single session.
exec "$APPDIR/sdrpp.aarch64" -r "$APPDIR/conf" --autostart "$@"
