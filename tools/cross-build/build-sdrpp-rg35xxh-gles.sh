#!/usr/bin/env bash
set -euxo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
SR=/opt/x55/sdrpp-sysroot
TC=$HERE/sdrpp-rg35xxh-toolchain.cmake
# Bibliotecas compartilhadas entre os aparelhos: sempre ARMv8.0 (a primeira compilacao vale para todos).
DEPS_TC=$HERE/sdrpp-r36s-toolchain.cmake
SRC="$(cd "$HERE/../.." && pwd)"
W=/opt/x55/work; mkdir -p $W
export PKG_CONFIG_SYSROOT_DIR=$SR PKG_CONFIG_LIBDIR=$SR/usr/local/lib/pkgconfig:$SR/usr/lib/aarch64-linux-gnu/pkgconfig:$SR/usr/share/pkgconfig
J=${JOBS:-12}
if [ ! -f $SR/usr/local/lib/librtlsdr.so ]; then
  [ -d $W/rtl-sdr ] || git clone --depth 1 --branch v2.0.3 https://github.com/osmocom/rtl-sdr.git $W/rtl-sdr
  cmake -S $W/rtl-sdr -B $W/rtl-sdr/build -G Ninja -DCMAKE_TOOLCHAIN_FILE=$DEPS_TC -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr/local \
    -DDETACH_KERNEL_DRIVER=ON -DENABLE_ZEROCOPY=OFF -DINSTALL_UDEV_RULES=OFF
  cmake --build $W/rtl-sdr/build -j$J
  DESTDIR=$SR cmake --install $W/rtl-sdr/build
fi
if [ ! -f $SR/usr/local/lib/librtaudio.so ]; then
  [ -d $W/rtaudio ] || git clone --depth 1 --branch 6.0.1 https://github.com/thestk/rtaudio.git $W/rtaudio
  cmake -S $W/rtaudio -B $W/rtaudio/build -G Ninja -DCMAKE_TOOLCHAIN_FILE=$DEPS_TC -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr/local \
    -DBUILD_SHARED_LIBS=ON -DRTAUDIO_API_ALSA=ON -DRTAUDIO_API_PULSE=OFF -DRTAUDIO_API_JACK=OFF -DRTAUDIO_API_OSS=OFF -DRTAUDIO_BUILD_TESTING=OFF
  cmake --build $W/rtaudio/build -j$J
  DESTDIR=$SR cmake --install $W/rtaudio/build
fi
if [ ! -f $SR/usr/local/lib/libglfw.so ]; then
  rm -rf $SR/usr/include/GLFW $SR/usr/lib/aarch64-linux-gnu/libglfw.* $SR/usr/lib/aarch64-linux-gnu/libglfw3.* $SR/usr/lib/aarch64-linux-gnu/pkgconfig/glfw3.pc
  [ -d $W/glfw ] || git clone --depth 1 --branch 3.3.8 https://github.com/glfw/glfw.git $W/glfw
  cmake -S $W/glfw -B $W/glfw/build -G Ninja -DCMAKE_TOOLCHAIN_FILE=$DEPS_TC -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr/local \
    -DBUILD_SHARED_LIBS=ON -DGLFW_BUILD_EXAMPLES=OFF -DGLFW_BUILD_TESTS=OFF -DGLFW_BUILD_DOCS=OFF -DGLFW_BUILD_WAYLAND=OFF
  cmake --build $W/glfw/build -j$J
  DESTDIR=$SR cmake --install $W/glfw/build
fi
bash "$HERE/build-volk.sh"
bash "$HERE/add-audio-codecs.sh"
mapfile -t dis < <(sed -n 's/^option(\(OPT_BUILD_[A-Z0-9_]*\) .*/-D\1=OFF/p' $SRC/CMakeLists.txt)
cmake -S $SRC -B $W/sdrpp-rg35xxh-gles -G Ninja -DCMAKE_TOOLCHAIN_FILE=$TC "${dis[@]}" \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr -DOPT_BACKEND_GLFW=ON -DOPT_BACKEND_GLFW_GLES=ON -DOPT_BACKEND_ANDROID=OFF \
  -DOpenGL_GL_PREFERENCE=LEGACY -DUSE_INTERNAL_LIBCORRECT=ON -DHAVE_SSE=OFF -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  -DOPT_RECORDER_CODECS=ON -DOPT_BUILD_RTL_SDR_SOURCE=ON -DOPT_BUILD_RADIO=ON -DOPT_BUILD_AUDIO_SINK=ON -DOPT_BUILD_FREQUENCY_MANAGER=ON
cmake --build $W/sdrpp-rg35xxh-gles -j$J --target sdrpp rtl_sdr_source radio audio_sink frequency_manager
file $W/sdrpp-rg35xxh-gles/sdrpp $W/sdrpp-rg35xxh-gles/core/libsdrpp_core.so
