#!/usr/bin/env bash
# Sysroot arm64 (buster, glibc 2.28) com as dependencias do SDR++ + rtl-sdr/rtaudio compilados.
set -euxo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
SR=/opt/x55/sdrpp-sysroot
if ! { [ -f $SR/usr/include/fftw3.h ] && [ -f $SR/usr/include/c++/8/vector ]; }; then
  rm -rf $SR
  mmdebstrap --variant=extract --architectures=arm64 \
    --aptopt='Acquire::Check-Valid-Until "false"' \
    --keyring=/usr/share/keyrings/debian-archive-removed-keys.gpg \
    --include=libc6-dev,libgcc-8-dev,libstdc++-8-dev,linux-libc-dev,libsdl2-dev,libgles2-mesa-dev,libegl1-mesa-dev,libfftw3-dev,libglfw3-dev,libvolk1-dev,libzstd-dev,libasound2-dev,libusb-1.0-0-dev,libgl1-mesa-dev,libx11-dev,libxrandr-dev,libxinerama-dev,libxcursor-dev,libxi-dev \
    buster $SR "deb http://archive.debian.org/debian buster main"
  python3 /c/DEV/SMG-X55/toolchain/fixlinks.py $SR 2>/dev/null || python3 /mnt/c/DEV/SMG-X55/toolchain/fixlinks.py $SR
fi
