#!/bin/sh
# SPDX-License-Identifier: MIT
# alz-bzip2-pin.sh - src/alz/bzip2/ae_bzip2.c is still the alzegg clean room's file (commit 1f844a6; D-072), and the folder
# holds nothing but it and FultaArc's ae.h. A change to the file is a change to clean-room output: make it in the room.
# Run by `make test`; exit status 1 on any difference.
set -eu
cd "$(dirname "$0")/../../src/alz/bzip2"
if command -v sha256sum >/dev/null 2>&1; then sha256sum -c ../bzip2.sha256 >/dev/null; else shasum -a 256 -c ../bzip2.sha256 >/dev/null; fi
have=$(find . ! -name . -prune ! -name '.*' ! -name '*~' ! -name '*.swp' | sort | tr '\n' ' ')
[ "$have" = "./ae.h ./ae_bzip2.c " ] || { echo "alz-bzip2-pin: src/alz/bzip2/ holds $have" >&2; exit 1; }
echo "alz-bzip2-pin: src/alz/bzip2/ae_bzip2.c matches the clean room"
