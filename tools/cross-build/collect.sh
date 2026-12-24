#!/usr/bin/env bash
set -eu
HERE="$(cd "$(dirname "$0")" && pwd)"
BUILD="$(cd "$HERE/../.." && pwd)/../SDRPlusPlus-Handheld-build"
W=/opt/x55/work/sdrpp; S=/opt/x55/sdrpp-sysroot
D="$BUILD/out"
rm -rf "$D"; mkdir -p "$D/modules" "$D/lib"
cp $W/sdrpp $W/core/libsdrpp_core.so "$D/"
cp $W/source_modules/rtl_sdr_source/rtl_sdr_source.so $W/sink_modules/audio_sink/audio_sink.so $W/decoder_modules/radio/radio.so $W/misc_modules/frequency_manager/frequency_manager.so "$D/modules/"
for l in $S/usr/local/lib/libglfw.so.3 $S/usr/local/lib/librtlsdr.so.0 $S/usr/local/lib/librtaudio.so.7 $S/usr/local/lib/libvolk.so.3.1 $S/usr/lib/aarch64-linux-gnu/libfftw3f.so.3; do cp -L "$l" "$D/lib/"; done
ls -lR "$D"
