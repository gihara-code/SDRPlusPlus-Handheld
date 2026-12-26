#!/usr/bin/env bash
# Invoked inside the ARM64 builder, with source mounted read-only at /src.
set -euo pipefail
test "$(gcc -dumpmachine)" = aarch64-linux-gnu
pkg-config --modversion fftw3f volk glfw3 libzstd librtlsdr libusb-1.0 rtaudio

g++ -std=c++17 -O2 -pthread -I/src/core/src \
    /src/ports/x55/test_audio_stream.cpp -o /out/test-audio-stream -lvolk
/out/test-audio-stream
echo "PASS: non-blocking DSP stream read"

g++ -std=c++17 -O2 -pthread /src/ports/x55/test_audio_fifo.cpp -o /out/test-audio-fifo
/out/test-audio-fifo

g++ -std=c++17 -O2 -pthread -I/src/core/src /src/ports/x55/test_rds_text.cpp \
    /src/decoder_modules/radio/src/rds.cpp -o /out/test-rds-text
/out/test-rds-text

g++ -std=c++17 -O2 -pthread -I/src/core/src -I/src/core/src/imgui \
    /src/ports/x55/test_virtual_mouse.cpp \
    /src/core/src/gui/handheld/controller_input.cpp \
    /src/core/src/gui/handheld/input_mapping.cpp \
    /src/core/src/gui/handheld/virtual_mouse.cpp \
    /src/core/src/gui/handheld/gamepad_mappings.cpp \
    /src/core/src/gui/handheld/evdev_gamepad.cpp \
    /src/core/src/imgui/imgui.cpp \
    /src/core/src/imgui/imgui_draw.cpp \
    /src/core/src/imgui/imgui_tables.cpp \
    /src/core/src/imgui/imgui_widgets.cpp \
    -o /out/test-virtual-mouse
/out/test-virtual-mouse

g++ -std=c++17 -O2 -I/src/core/src \
    /src/ports/x55/test_bands.cpp /src/core/src/gui/handheld/bands.cpp \
    -o /out/test-bands
/out/test-bands

g++ -std=c++17 -O2 -I/src/core/src \
    /src/ports/x55/test_scanner.cpp \
    /src/core/src/gui/handheld/scanner_engine.cpp \
    /src/core/src/gui/handheld/bands.cpp \
    -o /out/test-scanner
/out/test-scanner

g++ -std=c++17 -O2 -I/src/core/src \
    /src/ports/x55/test_gamepad_mappings.cpp \
    /src/core/src/gui/handheld/gamepad_mappings.cpp \
    /src/core/src/gui/handheld/evdev_gamepad.cpp \
    -o /out/test-gamepad-mappings
/out/test-gamepad-mappings

mapfile -t disabled_modules < <(
    sed -n 's/^option(\(OPT_BUILD_[A-Z0-9_]*\) .*/-D\1=OFF/p' /src/CMakeLists.txt
)
cmake -S /src -B /out/cmake "${disabled_modules[@]}" \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr \
    -DOPT_BACKEND_GLFW=ON -DOPT_BACKEND_ANDROID=OFF \
    -DOpenGL_GL_PREFERENCE=LEGACY \
    -DUSE_INTERNAL_LIBCORRECT=ON -DHAVE_SSE=OFF \
    -DOPT_RECORDER_CODECS=ON -DOPT_BUILD_RTL_SDR_SOURCE=ON -DOPT_BUILD_RADIO=ON \
    -DOPT_BUILD_AUDIO_SINK=ON -DOPT_BUILD_FREQUENCY_MANAGER=ON

# The existing QEMU environment can sporadically crash compiler/build processes.
# Retry only that failure, keeping normal compiler diagnostics fatal.
for attempt in 1 2 3; do
    if cmake --build /out/cmake --parallel "${JOBS:-1}" \
        --target sdrpp rtl_sdr_source radio audio_sink frequency_manager \
        2>&1 | tee "/out/compile-attempt-$attempt.log"; then
        break
    fi
    if [[ "$attempt" == 3 ]] || ! grep -qE \
        'internal compiler error: Segmentation fault|Segmentation fault \(core dumped\)' \
        "/out/compile-attempt-$attempt.log"; then
        exit 1
    fi
    echo "Retrying incremental build after a build-process segmentation fault ($attempt/3)."
done

file /out/cmake/sdrpp /out/cmake/core/libsdrpp_core.so
readelf -h /out/cmake/sdrpp
