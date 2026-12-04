#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Assemble the m1n1 boot payload:
#   m1n1.bin + chosen.bootargs=<...>\n + DTB + Image.gz + rootfs.cpio.gz
set -euo pipefail

ROOT=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)

M1N1=${M1N1:-$ROOT/artifacts/m1n1/m1n1.bin}
KERNEL=${KERNEL:-$ROOT/artifacts/kernel/Image.gz}
DTB=${DTB:-$ROOT/artifacts/kernel/t7000-n56.dtb}
ROOTFS=${ROOTFS:-$ROOT/build/output/images/rootfs.cpio.gz}
OUT=${OUT:-$ROOT/artifacts/m1n1-linux-buildroot-pongo.bin}
BOOTARGS=${BOOTARGS:-console=tty0 nokaslr fbcon=nodefer consoleblank=0}

log() { printf '[payload] %s\n' "$*"; }
die() { printf '[payload] error: %s\n' "$*" >&2; exit 1; }

case "$BOOTARGS" in
    *$'\n'*) die "BOOTARGS must be a single line" ;;
esac

if [ ! -s "$ROOTFS" ] && [ -s "$ROOT/artifacts/rootfs/rootfs.cpio.gz" ]; then
    ROOTFS="$ROOT/artifacts/rootfs/rootfs.cpio.gz"
fi

missing=()
for f in "$M1N1" "$DTB" "$KERNEL" "$ROOTFS"; do
    [ -s "$f" ] || missing+=("$f")
done

if [ ${#missing[@]} -ne 0 ]; then
    if [ -s "$OUT" ]; then
        log "missing inputs, keeping existing payload:"
        printf '  %s\n' "${missing[@]}" >&2
        log "using $OUT"
        exit 0
    fi
    printf '[payload] error: missing inputs:\n' >&2
    printf '  %s\n' "${missing[@]}" >&2
    exit 1
fi

mkdir -p "$(dirname "$OUT")"
tmp=$(mktemp "$OUT.tmp.XXXXXX")
trap 'rm -f "$tmp"' EXIT

cat "$M1N1" > "$tmp"
printf 'chosen.bootargs=%s\n' "$BOOTARGS" >> "$tmp"
cat "$DTB" "$KERNEL" "$ROOTFS" >> "$tmp"
chmod 0644 "$tmp"
mv "$tmp" "$OUT"
trap - EXIT

log "bootargs: $BOOTARGS"
log "m1n1:     $(stat -c %s "$M1N1") bytes"
log "DTB:      $(stat -c %s "$DTB") bytes"
log "kernel:   $(stat -c %s "$KERNEL") bytes"
log "rootfs:   $(stat -c %s "$ROOTFS") bytes"
log "payload:  $(stat -c %s "$OUT") bytes"
sha256sum "$OUT"
