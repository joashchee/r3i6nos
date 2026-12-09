# The shared Buildroot host image (Pockette's firmware build, 2026-12-08): Debian 12 with what Buildroot, a Linux kernel and U-Boot need on the
# build host. Nothing from the repo is baked in. The user is `builder`, uid 1000 (Buildroot refuses to run as root).
# On an arm64 host (always: this image is run as linux/arm64) Buildroot builds its own arm64 toolchain, so no cross gcc is installed.
# Built by scripts/r36s-image.sh (tag r36s-buildroot:<hash of this file>).
FROM debian:12
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update \
 && apt-get install -y --no-install-recommends \
      build-essential bc bison bzip2 ca-certificates cpio device-tree-compiler diffutils file flex git libncurses-dev libssl-dev patch perl python3 rsync sed unzip wget which xz-utils \
 && rm -rf /var/lib/apt/lists/*
RUN useradd -m -u 1000 builder && mkdir -p /build /dl /artifacts && chown builder:builder /build /dl /artifacts
USER builder
WORKDIR /build
