# VitaPlugTV build environment: Ubuntu 24.04 + VitaSDK (vdpm, all packages: vita2d, libpng, freetype...)
# + host gcc for the desktop test bench + rsvg/pngquant/fonttools for the assets.
#   docker build -t vitaplugtv-sdk docker      (scripts/vita.sh does it on first use)
FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive \
    VITASDK=/usr/local/vitasdk
ENV PATH=$VITASDK/bin:$PATH

RUN apt-get update && apt-get install -y --no-install-recommends \
        ca-certificates curl wget git make cmake ninja-build python3 \
        bzip2 xz-utils tar file sudo \
        pngquant librsvg2-bin imagemagick zip \
    && rm -rf /var/lib/apt/lists/*

# Toolchain + all VitaSDK packages (vita2d, libpng, freetype, ...)
RUN git clone --depth 1 https://github.com/vitasdk/vdpm /opt/vdpm \
    && cd /opt/vdpm \
    && ./bootstrap-vitasdk.sh \
    && ./install-all.sh

# Asset tooling (font instancing of the Exo 2 / JetBrains Mono variable fonts)
RUN apt-get update && apt-get install -y --no-install-recommends python3-fonttools \
    && rm -rf /var/lib/apt/lists/*

# Host toolchain for the desktop test bench
RUN apt-get update && apt-get install -y --no-install-recommends gcc libc6-dev libfreetype-dev libpng-dev unzip fonts-noto-cjk \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /work
CMD ["bash"]
