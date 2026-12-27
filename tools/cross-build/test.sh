#!/usr/bin/env bash
# Testes no PC, sem aparelho: os testes C++ de ports/x55 compilados para arm64 (mesmos de compile.sh)
# e o carregamento das bibliotecas de cada pacote GLES ja montado, tudo sob qemu-aarch64.
# Nao exercita tela, GPU, Wayland, audio, controle nem RTL-SDR.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
SRC="$(cd "$HERE/../.." && pwd)"
BUILD="$SRC/../SDRPlusPlus-Handheld-build"
SR=/opt/x55/sdrpp-sysroot
OUT=/opt/x55/work/tests
mkdir -p "$OUT"; cd "$OUT"  # o teste do mouse virtual grava imgui.ini na pasta atual

C=$SRC/core/src; H=$C/gui/handheld; T=$SRC/ports/x55
cxx() {
  local name=$1; shift
  clang++ --target=aarch64-linux-gnu --sysroot=$SR -mcpu=cortex-a35 -fuse-ld=lld --rtlib=libgcc -L$SR/usr/local/lib \
    -std=c++17 -O2 -pthread -I$C -I$C/imgui "$@" -o "$OUT/$name"
}
run() { qemu-aarch64 -L $SR -E LD_LIBRARY_PATH=/usr/local/lib "$OUT/$1" && echo "PASS: $1"; }

cxx audio-stream $T/test_audio_stream.cpp -lvolk;                               run audio-stream
cxx audio-fifo $T/test_audio_fifo.cpp;                                          run audio-fifo
cxx dsp-reference $T/test_dsp_reference.cpp -lvolk;                             run dsp-reference
cxx rds-text $T/test_rds_text.cpp $SRC/decoder_modules/radio/src/rds.cpp;       run rds-text
cxx async-reader $T/test_async_reader.cpp;                                      run async-reader
cxx iq-buffer $T/test_iq_buffer.cpp -lvolk;                                run iq-buffer
cxx resampler $T/test_resampler.cpp -fsanitize=shift,float-cast-overflow -fsanitize-trap=all -lvolk;  run resampler
cxx splitter $T/test_splitter.cpp -lvolk;                                   run splitter
cxx fft-plan $T/test_fft_plan.cpp -lfftw3f;                                run fft-plan
cxx raw-demod $T/test_raw_demod.cpp -I$SRC/decoder_modules/radio/src -ffunction-sections -Wl,--gc-sections -lvolk; run raw-demod
cxx virtual-mouse $T/test_virtual_mouse.cpp $H/controller_input.cpp $H/virtual_mouse.cpp \
  $H/gamepad_mappings.cpp $H/evdev_gamepad.cpp $H/input_mapping.cpp $C/imgui/imgui.cpp $C/imgui/imgui_draw.cpp \
  $C/imgui/imgui_tables.cpp $C/imgui/imgui_widgets.cpp;                         run virtual-mouse
cxx input-mapping $T/test_input_mapping.cpp $H/input_mapping.cpp;              run input-mapping
cxx recording $T/test_recording.cpp $C/recording/recorder.cpp $C/recording/encoder.cpp \
  $C/recording/metadata.cpp $C/utils/flog.cpp -DSDRPP_HAVE_MP3 -DSDRPP_HAVE_FLAC -lvolk -lmp3lame -lFLAC -logg -lstdc++fs
run recording
cxx bands $T/test_bands.cpp $H/bands.cpp;                                       run bands
cxx scanner $T/test_scanner.cpp $H/scanner_engine.cpp $H/bands.cpp -lfftw3f -lvolk; run scanner
cxx gamepad-mappings $T/test_gamepad_mappings.cpp $H/gamepad_mappings.cpp $H/evdev_gamepad.cpp
run gamepad-mappings

# Toda dependencia de cada binario do pacote precisa resolver (pacote + sysroot).
for dev in r36s x55 airx rg35xxh; do
  P="$BUILD/dist-gles-$dev/package/sdrpp-$dev"
  [ -d "$P" ] || { echo "PULADO: pacote $dev nao montado"; continue; }
  for f in "$P/sdrpp.aarch64" "$P"/modules/*.so; do
    list=$(qemu-aarch64 -L $SR $SR/lib/aarch64-linux-gnu/ld-linux-aarch64.so.1 \
      --library-path "$P/libs.aarch64:$SR/usr/lib/aarch64-linux-gnu:$SR/lib/aarch64-linux-gnu" --list "$f")
    ! grep -q 'not found' <<<"$list" || { echo "FALHA: $dev $(basename "$f")"; grep 'not found' <<<"$list"; exit 1; }
  done
  echo "PASS: bibliotecas do pacote $dev resolvem"
done
