#!/bin/sh
# Builds static tzsp_forwarder binaries that run on most Linux routers, whatever libc or libpcap
# they have. Needs zig (https://ziglang.org/download/, or pip install ziglang), make, flex, bison and curl.
#
#   contrib/tzsp_forwarder_build.sh <output dir> [arch]...
#
# Why zig: it is only used here as a C compiler, "zig cc". One install of it builds static programs for
# every arch below, where gcc needs a separate cross toolchain and libc for each. Routers and the
# people installing on them never need it.
#
# arch is any of amd64 arm64 armv7 mips mipsel, all of them when left off.
# arm and mips are soft float, since a lot of routers have no FPU.
#
# .github/workflows/tzsp.yml runs this to make the files tzsp_forwarder_install.sh downloads. The
# only things that go in them are:
#   tzsp_forwarder.c  from the directory this script is in
#   libpcap           downloaded from tcpdump.org, and checked against the SHA-256 below
#   musl              the libc that comes with zig
#
# Writes to <output dir> and a temporary directory that is removed at the end, and nowhere else
# other than zig's own cache.
#
# SPDX-License-Identifier: Apache-2.0

set -eu

# Change both together, the version and the SHA-256 of its libpcap-<version>.tar.gz
PCAP=1.10.5
PCAP_SHA256=37ced90a19a302a7f32e458224a00c365c117905c2cd35ac544b6880a81488f0

[ $# -ge 1 ] || { echo "Usage: $0 <output dir> [amd64|arm64|armv7|mips|mipsel]..." >&2; exit 1; }
SRC=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$1"
OUT=$(cd "$1" && pwd)
shift
[ $# -gt 0 ] || set -- amd64 arm64 armv7 mips mipsel
ZIG=${ZIG:-zig}     # Can be more than one word, such as "python3 -m ziglang"

WORK=$(mktemp -d)
trap '/bin/rm -rf "$WORK"' EXIT
cd "$WORK"
curl -fsSL -o pcap.tar.gz "https://www.tcpdump.org/release/libpcap-$PCAP.tar.gz"
# Linux has sha256sum, macOS has shasum
SUM=$( (sha256sum pcap.tar.gz 2>/dev/null || shasum -a 256 pcap.tar.gz) | cut -d' ' -f1)
[ "$SUM" = "$PCAP_SHA256" ] || { echo "ERROR - libpcap checksum doesn't match" >&2; exit 1; }

# Builds libpcap and then the forwarder for the arch $1, each in a directory of its own
build() {
    case $1 in
        amd64)  target=x86_64-linux-musl     cpu=baseline ;;
        arm64)  target=aarch64-linux-musl    cpu=baseline ;;
        armv7)  target=arm-linux-musleabi    cpu=generic+v7a+soft_float ;;
        mips)   target=mips-linux-musleabi   cpu=mips32r2+soft_float ;;
        mipsel) target=mipsel-linux-musleabi cpu=mips32r2+soft_float ;;
        *) echo "ERROR - Unknown arch $1" >&2; return 1 ;;
    esac
    mkdir "$1"
    tar xzf pcap.tar.gz -C "$1" --strip-components=1
    (
        cd "$1"
        # Capturing from network interfaces is all that is needed, so leave out everything else
        CC="$ZIG cc -target $target -mcpu=$cpu" AR="$ZIG ar" RANLIB="$ZIG ranlib" CFLAGS=-Os \
            ./configure --host="$target" --with-pcap=linux --disable-shared --without-libnl \
            --disable-usb --disable-bluetooth --disable-dbus --disable-rdma
        make libpcap.a
        # -static so it needs nothing from the router, -s leaves out symbols to make it smaller
        # shellcheck disable=SC2086
        $ZIG cc -target $target -mcpu=$cpu -static -Os -s -Wall -Werror -I. \
            "$SRC/tzsp_forwarder.c" libpcap.a -o "$OUT/tzsp_forwarder.linux-$1"
    ) > "$1.log" 2>&1 || { tail -30 "$1.log" >&2; echo "ERROR - $1 failed" >&2; return 1; }
    echo "Built tzsp_forwarder.linux-$1"
}

# All at the same time, then fail if any of them did
pids=
for arch in "$@"; do
    build "$arch" &
    pids="$pids $!"
done
rc=0
for pid in $pids; do wait "$pid" || rc=1; done
[ $rc = 0 ] || exit $rc

# libpcap is linked in, its license has to go along with the binaries
tar xzOf pcap.tar.gz "libpcap-$PCAP/LICENSE" > "$OUT/tzsp_forwarder.libpcap-LICENSE"
