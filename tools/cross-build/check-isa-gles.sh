HERE="$(cd "$(dirname "$0")" && pwd)"
BUILD="$(cd "$HERE/../.." && pwd)/../SDRPlusPlus-Handheld-build"
cd "$BUILD/dist-gles-$1/package/sdrpp-$1"
for f in sdrpp.aarch64 libs.aarch64/libsdrpp_core.so modules/*.so libs.aarch64/librtaudio.so.7 libs.aarch64/libglfw.so.3 libs.aarch64/libvolk.so.3.1; do
  n=$(llvm-objdump -d --mattr=+v8.2a,+lse,+dotprod,+fp16,+rcpc,+crc $f 2>/dev/null | grep -cE '[[:space:]](ldadd|ldclr|ldset|ldeor|swp|cas|stadd|stclr|stset|ldapr|sdot|udot|fmla.*h)[a-z0-9]*[[:space:]]' || true)
  echo "$f ARMv8.2-only-insns=$n"
done
