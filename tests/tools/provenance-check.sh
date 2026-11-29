#!/bin/sh
# SPDX-License-Identifier: MIT
# provenance-check.sh - the provenance record agrees with the tree. Run by `make test`; exit status 1 on any finding.
#
#   sh tests/tools/provenance-check.sh            check
#   sh tests/tools/provenance-check.sh --update   rewrite the hashes of docs/provenance/MANIFEST.txt (never of `pinned` files)
#
# MANIFEST.txt has one line for each .c and .h of include/ and src/: SHA-256, pin, origin, path. Origins: standard (published
# standards, vendored libraries, FultaArc's own), or a clean room's folder under docs/provenance. Pins: pinned (byte-identical to the
# room's file), amended (a room's work that FultaArc maintains), own. Changing a file means running --update and, for `amended`,
# saying in the commit what changed and from which source a format rule came.
set -eu
cd "$(dirname "$0")/../.."
m=docs/provenance/MANIFEST.txt
sha() { if command -v sha256sum >/dev/null 2>&1; then sha256sum "$@"; else shasum -a 256 "$@"; fi; }
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
fail=0
bad() { echo "provenance-check: $*" >&2; fail=1; }
find include src -name '*.[ch]' -type f | LC_ALL=C sort > "$tmp/files"
grep -v '^#' "$m" | awk '{print $4}' | LC_ALL=C sort > "$tmp/listed"
xargs sha256sum < "$tmp/files" 2>/dev/null > "$tmp/sums" || xargs shasum -a 256 < "$tmp/files" > "$tmp/sums"
if [ "${1:-}" = --update ]; then
  awk 'NR == FNR { h[$2] = $1; next } /^#/ || $2 == "pinned" || !($4 in h) { print; next } { $1 = h[$4]; print }' "$tmp/sums" "$m" > "$tmp/new"
  cat "$tmp/new" > "$m"
fi
comm -23 "$tmp/files" "$tmp/listed" > "$tmp/d"; [ ! -s "$tmp/d" ] || bad "not in MANIFEST.txt: $(tr '\n' ' ' < "$tmp/d")"
comm -13 "$tmp/files" "$tmp/listed" > "$tmp/d"; [ ! -s "$tmp/d" ] || bad "in MANIFEST.txt, not in the tree: $(tr '\n' ' ' < "$tmp/d")"
awk 'NR == FNR { h[$2] = $1; next } !/^#/ && ($4 in h) && h[$4] != $1 { print $4 " (" $2 ")" }' "$tmp/sums" "$m" > "$tmp/d"
[ ! -s "$tmp/d" ] || bad "changed since MANIFEST.txt (see --update): $(tr '\n' ' ' < "$tmp/d")"
xargs grep -L 'SPDX-License-Identifier:' < "$tmp/files" > "$tmp/d" || true
grep -v '^src/rar/15/enc/rar15\(_cipher\)\?\.h$' "$tmp/d" > "$tmp/e" || true   # two headers beside the pinned cipher are in its folder
grep -v '^src/alz/bzip2/ae_bzip2\.c$' "$tmp/e" > "$tmp/d" || true                # byte-identical: the room's file has none
[ ! -s "$tmp/d" ] || bad "no SPDX line: $(tr '\n' ' ' < "$tmp/d")"
# a SHA-256 has 64 digits: one that lost some checks nothing
grep -rnoE '(^|[^0-9a-fA-F])[0-9a-f]{50,}([^0-9a-fA-F]|$)' docs README.md README.ko.md THIRD_PARTY_NOTICES.md 2>/dev/null |
  grep -vE '[^0-9a-f][0-9a-f]{64}[^0-9a-f]?$' > "$tmp/d" || true
[ ! -s "$tmp/d" ] || bad "not 64 digits: $(cut -c1-120 "$tmp/d" | tr '\n' ' ')"
# paths a reader of the public tree does not have (the room's pages of rar/15/enc keep their own; its README says so)
grep -rnE '(^|[^A-Za-z0-9_/.-])(ops/|docs/specs/|docs/research/)' include src docs README.md THIRD_PARTY_NOTICES.md |
  grep -v '^docs/provenance/rar/15/' > "$tmp/d" || true
[ ! -s "$tmp/d" ] || bad "private path: $(cut -c1-120 "$tmp/d" | tr '\n' ' ')"
grep -lE 'GNU (Lesser )?General Public|[^A-Z]L?GPL|unRAR' vendor/lzma/*.c vendor/lzma/*.h > "$tmp/d" 2>/dev/null || true
[ ! -s "$tmp/d" ] || bad "license words in vendor/lzma: $(tr '\n' ' ' < "$tmp/d")"
[ "$fail" = 0 ] || exit 1
echo "provenance-check: $(wc -l < "$tmp/files" | tr -d ' ') source files agree with the manifest"
