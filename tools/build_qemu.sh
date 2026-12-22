#!/bin/sh
# Build qemu-system-aarch64 with the dwc2 fix Circle's USB stack needs.
# Usage: tools/build_qemu.sh [prefix]
#
# Stock QEMU's dwc2 host controller retries NAKed control and bulk transfers
# itself, which Circle does not expect, so its USB Ethernet never gets a
# reply. tools/qemu-patches holds the fix from Circle's QEMU fork. pixman and
# libslirp are built alongside and linked in, so no system packages beyond
# glib, SDL2, ninja and a C compiler are needed. The default prefix is
# build/qemu; tools/run_qemu.sh uses that build when it exists.
#
# QEMU will not build under a path with spaces, so the work happens in a
# temporary folder and the finished, relocatable install is copied over.
set -eu

QEMU=qemu-10.2.1
PIXMAN=pixman-0.46.4
SLIRP=libslirp-v4.9.1

top=$(cd "$(dirname "$0")/.." && pwd)
prefix=${1:-$top/build/qemu}
cache=$top/build/qemu-src
jobs=$(nproc)

mkdir -p "$cache"
fetch() {
    if [ ! -f "$cache/$1" ]; then
        curl -fsSL -o "$cache/$1.part" "$2"
        mv "$cache/$1.part" "$cache/$1"
    fi
    (cd "$cache" && echo "$3  $1" | sha256sum -c --quiet)
}
fetch $QEMU.tar.xz https://download.qemu.org/$QEMU.tar.xz \
    a3717477d8e2c84d630bfffbc20f6cd3293eb45aa1e6dac6d0cc27689991c9e1
fetch $PIXMAN.tar.gz https://cairographics.org/releases/$PIXMAN.tar.gz \
    d09c44ebc3bd5bee7021c79f922fe8fb2fb57f7320f55e97ff9914d2346a591c
fetch $SLIRP.tar.gz \
    https://gitlab.freedesktop.org/slirp/libslirp/-/archive/v4.9.1/$SLIRP.tar.gz \
    3caff6e2de445f4995629d4929c55419f661b2b1d14f12481e155a71c1e8f811

work=$(mktemp -d "${TMPDIR:-/tmp}/qemu-build.XXXXXX")
trap 'rm -r "$work"' EXIT
cd "$work"
for t in $QEMU.tar.xz $PIXMAN.tar.gz $SLIRP.tar.gz; do
    tar -xf "$cache/$t"
done

python3 -m venv venv
venv/bin/pip install -q meson
deps=$work/deps
export PKG_CONFIG_PATH=$deps/lib/pkgconfig

(cd $PIXMAN &&
    ../venv/bin/meson setup build --prefix="$deps" --libdir=lib \
        --buildtype=release --default-library=static \
        -Dtests=disabled -Ddemos=disabled >/dev/null &&
    ninja -C build -j"$jobs" install >/dev/null)
(cd $SLIRP &&
    ../venv/bin/meson setup build --prefix="$deps" --libdir=lib \
        --buildtype=release --default-library=static >/dev/null &&
    ninja -C build -j"$jobs" install >/dev/null)

cd $QEMU
for p in "$top"/tools/qemu-patches/*.patch; do
    patch -p1 --quiet < "$p"
done
mkdir build
cd build
# The bundled dtc trips over glibc's const-preserving memchr.
../configure --prefix="$work/install" --target-list=aarch64-softmmu \
    --enable-slirp --enable-sdl --enable-pixman --disable-docs \
    --extra-cflags=-Wno-error=discarded-qualifiers >/dev/null
make -j"$jobs" >/dev/null
make install >/dev/null

if [ -d "$prefix" ]; then
    rm -r "$prefix"
fi
mkdir -p "$(dirname "$prefix")"
cp -R "$work/install" "$prefix"
"$prefix/bin/qemu-system-aarch64" --version | head -1
