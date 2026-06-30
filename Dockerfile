# Cross-compile weather.app for the PocketBook 614W (firmware 4.4).
#
# The 614W needs the 2014 arm-obreey-linux-gnueabi toolchain (glibc 2.4 / gcc 4.1),
# which is a 32-bit x86 (i386) host binary — hence linux/386. On an aarch64 Pi it
# runs under qemu-i386 emulation (build.sh registers it).
#
# The SDK is cloned on the host by build.sh and COPYed in, so this image needs
# NO apt/network (apt postinst scripts fail under i386 emulation). It only runs
# the toolchain, whose only runtime dep (32-bit glibc) is in the base image.

# syntax=docker/dockerfile:1
FROM --platform=linux/386 i386/debian:bullseye-slim

COPY sdk /sdk
WORKDIR /work
COPY weather.c /work/

# Paths are fixed (confirmed from the SDK layout):
#   gcc     = /sdk/SDK_481/bin/arm-obreey-linux-gnueabi-gcc
#   sysroot = /sdk/SDK_481/arm-obreey-linux-gnueabi/sysroot
RUN set -eu; \
    GCC=/sdk/SDK_481/bin/arm-obreey-linux-gnueabi-gcc; \
    SYSROOT=/sdk/SDK_481/arm-obreey-linux-gnueabi/sysroot; \
    echo "=== gcc magic (7f454c46 = ELF; byte@18: 03=i386 3e=x86_64) ==="; \
    head -c 20 "$GCC" | od -An -tx1 || true; \
    "$GCC" weather.c -o weather.app \
        --sysroot="$SYSROOT" \
        -I"$SYSROOT/usr/local/include" \
        -L"$SYSROOT/usr/local/lib" \
        -Wl,-rpath-link,"$SYSROOT/usr/lib" \
        -linkview
