#!/bin/sh
# SPDX-License-Identifier: MIT
# build.sh - FultaArc: build the library comparison harnesses into build/bench/libs. MIT.
#
#   sh tools/bench/libs/build.sh          (run from the repository root; `make bench-libs` calls it after `make bench`)
#
# Each harness is built on its own; one whose library or headers are missing prints NOT BUILT and the rest go on.
# Every harness needs zlib (for its CRC check). Paths, when not on the compiler's default search path:
#   LIBS_CFLAGS   e.g. "-I/path/to/headers"   (zlib.h, archive.h, archive_entry.h)
#   ZLIB          default "-lz"         (or a path to libz.so.1)
#   LIBARCHIVE    default "-larchive"   (or a path to libarchive.so.13)
set -u
CC=${CC:-cc}
O=build/bench/libs
D=tools/bench/libs
ZLIB=${ZLIB:--lz}
LIBARCHIVE=${LIBARCHIVE:--larchive}
CF="-O2 -std=gnu17 -I$D ${LIBS_CFLAGS:-}"
mkdir -p "$O"
one() {   # name, then the compiler arguments
    n=$1; shift
    if "$CC" $CF "$@" -o "$O/$n" 2>"$O/$n.log"; then echo "built: $O/$n"; else echo "NOT BUILT: $n (see $O/$n.log)"; fi
}
one run $D/run.c
[ -f build/bench/libfultaarc.a ] || { echo "NOT BUILT: h_fultaarc (run make bench first)"; }
[ -f build/bench/libfultaarc.a ] && one h_fultaarc -Iinclude $D/h_fultaarc.c build/bench/libfultaarc.a $ZLIB -lm -lpthread
[ -f build/bench/libfultaarc.a ] && one h_fultaarc_stream -Iinclude $D/h_fultaarc_stream.c build/bench/libfultaarc.a $ZLIB -lm -lpthread
one h_libarchive $D/h_libarchive.c $LIBARCHIVE $ZLIB
one h_miniz -DMINIZ_NO_ZLIB_COMPATIBLE_NAMES -Ivendor/miniz $D/h_miniz.c vendor/miniz/miniz.c $ZLIB
one h_zlib $D/h_zlib.c $ZLIB
