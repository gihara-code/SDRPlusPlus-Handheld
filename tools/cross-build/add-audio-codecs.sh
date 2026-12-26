#!/usr/bin/env bash
# Acrescenta libmp3lame, libFLAC e libogg (pacotes oficiais do buster arm64) ao sysroot
# ja criado pelo setup-sysroot.sh, sem recria-lo. Nao faz nada se ja estiverem la.
set -euo pipefail
SR=/opt/x55/sdrpp-sysroot
PKGS="libmp3lame-dev libmp3lame0 libflac-dev libflac8 libogg-dev libogg0"

installed() {
  local f
  for f in usr/include/lame/lame.h usr/include/FLAC/stream_encoder.h usr/include/ogg/ogg.h \
           usr/lib/aarch64-linux-gnu/libmp3lame.so usr/lib/aarch64-linux-gnu/libFLAC.so usr/lib/aarch64-linux-gnu/libogg.so \
           usr/share/doc/libmp3lame0/copyright usr/share/doc/libflac8/copyright usr/share/doc/libogg0/copyright; do
    [ -e "$SR/$f" ] || return 1
  done
}

if installed; then echo "add-audio-codecs: ja instalado em $SR"; exit 0; fi
[ -f "$SR/usr/include/fftw3.h" ] || { echo "add-audio-codecs: sysroot ausente, rode setup-sysroot.sh" >&2; exit 1; }

# apt isolado: nao le nem altera a configuracao e o estado do apt do host.
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
mkdir -p "$T/etc/parts" "$T/state/lists/partial" "$T/cache/archives/partial" "$T/debs" "$T/root"
: > "$T/state/status"
echo "deb [signed-by=/usr/share/keyrings/debian-archive-removed-keys.gpg] http://archive.debian.org/debian buster main" > "$T/etc/sources.list"
cat > "$T/apt.conf" <<EOF
#clear APT::Architectures;
APT::Architecture "arm64";
APT::Architectures { "arm64"; };
APT::Sandbox::User "root";
APT::Update::Error-Mode "any";
Acquire::Check-Valid-Until "false";
Acquire::Languages "none";
Dir::Etc "$T/etc";
Dir::Etc::sourcelist "$T/etc/sources.list";
Dir::Etc::sourceparts "-";
Dir::Etc::parts "$T/etc/parts";
Dir::State "$T/state";
Dir::State::status "$T/state/status";
Dir::Cache "$T/cache";
EOF
export APT_CONFIG="$T/apt.conf"
apt-get update -q
(cd "$T/debs" && apt-get download -q $PKGS)
for d in "$T"/debs/*.deb; do
  echo "add-audio-codecs: $(dpkg-deb -f "$d" Package) $(dpkg-deb -f "$d" Version)"
  dpkg-deb -x "$d" "$T/root"
done
cp -a "$T/root/usr/." "$SR/usr/"
installed || { echo "add-audio-codecs: arquivos esperados ausentes apos a extracao" >&2; exit 1; }
echo "add-audio-codecs: instalado em $SR"
