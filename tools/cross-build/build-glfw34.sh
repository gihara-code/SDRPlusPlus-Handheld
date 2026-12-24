#!/usr/bin/env bash
set -euxo pipefail
SR=/opt/x55/sdrpp-sysroot; W=/opt/x55/work
TC=/mnt/c/DEV/SDRPlusPlus-Handheld-build/sdrpp-r36s-toolchain.cmake
export PKG_CONFIG_SYSROOT_DIR=$SR PKG_CONFIG_LIBDIR=$SR/usr/local/lib/pkgconfig:$SR/usr/lib/aarch64-linux-gnu/pkgconfig:$SR/usr/share/pkgconfig
[ -d $W/glfw34 ] || git clone --depth 1 --branch 3.4 https://github.com/glfw/glfw.git $W/glfw34
rm -rf $W/glfw34/build /opt/x55/glfw34-out
cmake -S $W/glfw34 -B $W/glfw34/build -G Ninja -DCMAKE_TOOLCHAIN_FILE=$TC -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr \
  -DBUILD_SHARED_LIBS=ON -DGLFW_BUILD_EXAMPLES=OFF -DGLFW_BUILD_TESTS=OFF -DGLFW_BUILD_DOCS=OFF \
  -DGLFW_BUILD_WAYLAND=ON -DGLFW_BUILD_X11=ON -DCMAKE_POLICY_VERSION_MINIMUM=3.5
cmake --build $W/glfw34/build -j12
DESTDIR=/opt/x55/glfw34-out cmake --install $W/glfw34/build
ls -l /opt/x55/glfw34-out/usr/lib/*/libglfw* /opt/x55/glfw34-out/usr/lib/libglfw* 2>/dev/null
readelf -d $(ls /opt/x55/glfw34-out/usr/lib/*/libglfw.so.3.4 /opt/x55/glfw34-out/usr/lib/libglfw.so.3.4 2>/dev/null | head -1) | grep NEEDED
strings $(ls /opt/x55/glfw34-out/usr/lib/*/libglfw.so.3.4 /opt/x55/glfw34-out/usr/lib/libglfw.so.3.4 2>/dev/null | head -1) | grep -E "libwayland-client|libxkbcommon.so|libdecor" | head
