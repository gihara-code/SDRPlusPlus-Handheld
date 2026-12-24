#!/usr/bin/env bash
set -euxo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
SR=/opt/x55/sdrpp-sysroot; T=/opt/x55/sysroot-wl
rm -rf $T
mmdebstrap --variant=extract --architectures=arm64 \
  --aptopt='Acquire::Check-Valid-Until "false"' \
  --keyring=/usr/share/keyrings/debian-archive-removed-keys.gpg \
  --include=libwayland-dev,libxkbcommon-dev,wayland-protocols,libwayland-egl-backend-dev,libwayland-client0,libwayland-cursor0,libwayland-egl1,libxkbcommon0 \
  buster $T "deb http://archive.debian.org/debian buster main"
cp -a --no-clobber $T/usr/. $SR/usr/ 2>/dev/null || true
cp -a --no-clobber $T/lib/. $SR/lib/ 2>/dev/null || true
python3 "$HERE/fixlinks.py" $SR
ls $SR/usr/include/wayland-client.h $SR/usr/include/xkbcommon/xkbcommon.h $SR/usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml
