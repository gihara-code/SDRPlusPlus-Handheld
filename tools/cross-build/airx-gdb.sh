#!/bin/bash
export XDG_RUNTIME_DIR=/var/run/0-runtime-dir WAYLAND_DISPLAY=wayland-1 XDG_SESSION_TYPE=wayland LIBDECOR_PLUGIN_DIR=/nonexistent
unset DISPLAY
G=/storage/roms/ports/sdrpp-airx
cd $G
export LD_LIBRARY_PATH=$G/libs.aarch64:$G
export SDRPP_AUDIO_BUFFER_MS=50
gdb -batch -ex "handle SIGPIPE nostop noprint pass" -ex run -ex "info registers x0 x1 x2 x3 sp pc lr" -ex "x/6i $pc-8" -ex "p $_siginfo._sifields._sigfault.si_addr" -ex "info proc mappings" --args ./sdrpp.aarch64 -r $G/conf --autostart --handheld-only > /tmp/gdb.out 2>&1 &
GP=$!
sleep 25
pkill -TERM -P $GP 2>/dev/null
tail -80 /tmp/gdb.out | grep -A60 SIGSEGV; grep -E "libsdrpp_core.so|\[heap\]" /tmp/gdb.out | head -5
