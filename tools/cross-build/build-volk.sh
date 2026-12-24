#!/usr/bin/env bash
# VOLK com os kernels NEON, instalado em usr/local do sysroot.
# O libvolk1 do Debian 10 so traz as versoes genericas (uma amostra por vez) no arm64: no X55 isso
# custava ~2 nucleos e causava falhas de audio. Usa o toolchain ARMv8.0: a biblioteca vale para
# todos os aparelhos.
set -euxo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
SR=/opt/x55/sdrpp-sysroot; W=/opt/x55/work; mkdir -p $W
VER=v3.1.2
[ ! -f $SR/usr/local/lib/libvolk.so ] || exit 0
[ -d $W/volk ] || git clone --depth 1 --branch $VER --recurse-submodules --shallow-submodules https://github.com/gnuradio/volk.git $W/volk
rm -rf $W/volk/build
cmake -S $W/volk -B $W/volk/build -G Ninja -DCMAKE_TOOLCHAIN_FILE=$HERE/sdrpp-r36s-toolchain.cmake \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr/local -DBUILD_SHARED_LIBS=ON \
  -DENABLE_TESTING=OFF -DENABLE_MODTOOL=OFF -DENABLE_ORC=OFF -DCMAKE_POLICY_VERSION_MINIMUM=3.5
cmake --build $W/volk/build -j${JOBS:-12} --target volk
# So a biblioteca, os cabecalhos e o volk.pc (as ferramentas do VOLK nao sao usadas).
mkdir -p $SR/usr/local/lib/pkgconfig $SR/usr/local/include/volk
cp -a $W/volk/build/lib/libvolk.so* $SR/usr/local/lib/
cp $W/volk/include/volk/*.h $W/volk/build/include/volk/*.h $SR/usr/local/include/volk/
cp $W/volk/build/lib/volk.pc $SR/usr/local/lib/pkgconfig/ 2>/dev/null || cp $W/volk/build/volk.pc $SR/usr/local/lib/pkgconfig/
# Tira o VOLK 1.4 do caminho para nada ligar contra ele por engano.
rm -rf $SR/usr/include/volk $SR/usr/lib/aarch64-linux-gnu/libvolk.so* $SR/usr/lib/aarch64-linux-gnu/pkgconfig/volk.pc
