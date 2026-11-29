#!/bin/sh
# SPDX-License-Identifier: MIT
# rar-15-pin.sh - check that the RAR 1.x clean rooms' files are still byte-identical to what the rooms delivered.
#
#   src/rar/15/      rar15arc.c/.h and unpack15.c/.h from fultaarc-cleanroom-rar15 (final room HEAD b9fd1c0; kept in
#                    FultaArc's private record, D-027), pinned by src/rar/15.sha256 since they were copied (D-029).
#   src/rar/15/enc/  rar15_cipher.c from fultaarc-cleanroom-rar15-enc3, pinned by src/rar/15-enc.sha256 (D-048). Its two
#                    headers are FultaArc's own.
#
# The room's file names and its name are its record; only the folders are FultaArc's (D-069). FultaArc adapts the reader
# only from outside (src/rar/glue15.c). A change to these files is a change to clean-room output: make it in a reopened
# room, record it there, then copy and re-pin here. Provenance: docs/provenance/rar/15/.
#
# Two checks for each folder: every pinned file has its pinned hash, and the folder holds exactly the files named here
# (the Makefile compiles every .c in it). Hidden files and editor backups (*~, *.swp) are ignored.
# Run by `make test`; exit status 1 on any difference.
set -eu
cd "$(dirname "$0")/../../src/rar"

# pin FOLDER LIST EXTRA...: LIST holds the hashes; EXTRA are entries of the folder that are not pinned
pin() {
  dir=$1 list=$PWD/$2
  shift 2
  if command -v sha256sum >/dev/null 2>&1; then
    (cd "$dir" && sha256sum -c "$list" >/dev/null)
  else
    (cd "$dir" && shasum -a 256 -c "$list" >/dev/null)
  fi
  want=$({ sed 's/^[0-9a-f]*  //' "$list"; for x in "$@"; do echo "$x"; done; } | sort)
  have=$(cd "$dir" && find . ! -name . -prune ! -name '.*' ! -name '*~' ! -name '*.swp' | sed 's|^\./||' | sort)
  if [ "$want" != "$have" ]; then
    echo "rar-15-pin: src/rar/$dir/ does not hold exactly the pinned files" >&2
    echo "expected:" >&2; echo "$want" >&2
    echo "present:" >&2; echo "$have" >&2
    exit 1
  fi
  echo "rar-15-pin: src/rar/$dir/ matches the clean room ($(wc -l < "$list" | tr -d ' ') pinned files)"
}
pin 15 15.sha256 enc
pin 15/enc 15-enc.sha256 rar15.h rar15_cipher.h
