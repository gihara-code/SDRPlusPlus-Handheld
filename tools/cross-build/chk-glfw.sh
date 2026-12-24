F=/opt/x55/glfw34-out/usr/lib/libglfw.so.3.4
readelf -d $F | grep NEEDED
strings $F | grep -E "^libwayland-client|^libxkbcommon.so|^libdecor|^libwayland-egl|^libX11.so" | sort -u
llvm-objdump -d --mattr=+v8.2a,+lse $F | grep -cE '[[:space:]](ldadd|ldclr|ldset|swp|cas)[a-z0-9]*[[:space:]]' || true
