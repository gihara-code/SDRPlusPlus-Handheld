SR=/opt/x55/sdrpp-sysroot/usr/include
mkdir -p /opt/x55/wl-headers-backup
cp -n $SR/wayland-*.h /opt/x55/wl-headers-backup/
for f in wayland-client-core.h wayland-client.h wayland-util.h wayland-version.h wayland-client-protocol.h wayland-egl.h wayland-egl-core.h wayland-cursor.h; do
  [ -f /usr/include/$f ] && cp /usr/include/$f $SR/$f
done
grep -c WL_MARSHAL_FLAG_DESTROY $SR/wayland-client-core.h
