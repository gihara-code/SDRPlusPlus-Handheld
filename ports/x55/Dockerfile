ARG BASE_IMAGE=ghcr.io/monkeyx-net/portmaster-build-templates/portmaster-builder:aarch64-latest
FROM ${BASE_IMAGE}
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential ca-certificates cmake file git patchelf pkg-config python3 \
    libfftw3-dev libglfw3-dev libvolk2-dev libzstd-dev libasound2-dev \
    libusb-1.0-0-dev libgl1-mesa-dev libgl1-mesa-dri xvfb x11-apps \
    && rm -rf /var/lib/apt/lists/*
ARG RTLSDR_VERSION=2.0.3
RUN git clone --depth 1 --branch v${RTLSDR_VERSION} \
       https://github.com/osmocom/rtl-sdr.git /tmp/rtl-sdr \
    && cmake -S /tmp/rtl-sdr -B /tmp/rtl-sdr/build \
       -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr/local \
       -DDETACH_KERNEL_DRIVER=ON -DENABLE_ZEROCOPY=OFF \
       -DINSTALL_UDEV_RULES=OFF \
    && cmake --build /tmp/rtl-sdr/build --parallel 1 \
    && cmake --install /tmp/rtl-sdr/build \
    && ldconfig \
    && mkdir -p /usr/local/share/port-licenses \
    && cp /tmp/rtl-sdr/COPYING \
       /usr/local/share/port-licenses/LICENSE.librtlsdr.txt \
    && rm -rf /tmp/rtl-sdr
ARG RTAUDIO_VERSION=6.0.1
RUN git clone --depth 1 --branch ${RTAUDIO_VERSION} https://github.com/thestk/rtaudio.git /tmp/rtaudio \
    && cmake -S /tmp/rtaudio -B /tmp/rtaudio/build \
       -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr/local \
       -DBUILD_SHARED_LIBS=ON -DRTAUDIO_API_ALSA=ON \
       -DRTAUDIO_API_PULSE=OFF -DRTAUDIO_API_JACK=OFF -DRTAUDIO_API_OSS=OFF \
       -DRTAUDIO_BUILD_TESTING=OFF \
    && cmake --build /tmp/rtaudio/build --parallel 1 \
    && cmake --install /tmp/rtaudio/build \
    && ldconfig \
    && cp /tmp/rtaudio/LICENSE /usr/local/share/port-licenses/LICENSE.librtaudio.txt \
    && rm -rf /tmp/rtaudio
ENV PKG_CONFIG_PATH=/usr/local/lib/pkgconfig:/usr/local/lib/aarch64-linux-gnu/pkgconfig
WORKDIR /out
