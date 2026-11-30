# VitaPlugTV "Vita cost model" image: the core built for the console's CPU (32-bit ARM, Cortex-A9,
# ARM mode, -O3) and run under QEMU user mode with a plugin that counts instructions and memory
# accesses per frame (scripts/vitaperf.sh). Ubuntu's qemu-user has no plugin support, so QEMU's
# arm-linux-user is built from the release sources with --enable-plugins.
#   docker build -f docker/perf.Dockerfile -t vitaplugtv-perf docker
FROM ubuntu:24.04
RUN dpkg --add-architecture armhf && apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
      gcc-arm-linux-gnueabihf libc6-dev-armhf-cross zlib1g-dev:armhf gcc make ninja-build pkg-config \
      libglib2.0-dev flex bison python3 python3-venv ca-certificates curl xz-utils && rm -rf /var/lib/apt/lists/*
ARG QEMU=8.2.2
RUN curl -fsSL https://download.qemu.org/qemu-$QEMU.tar.xz | tar xJ -C /tmp && cd /tmp/qemu-$QEMU && \
    ./configure --target-list=arm-linux-user --enable-plugins --disable-system --disable-tools --disable-docs \
      --disable-werror --prefix=/usr/local >/dev/null && make -j"$(nproc)" >/dev/null && make install >/dev/null && \
    cp include/qemu/qemu-plugin.h /usr/local/include/ && cd / && rm -rf /tmp/qemu-$QEMU && qemu-arm --version | head -1
