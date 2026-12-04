#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Build the Hoolock kernel with the 4K-page config (A8/T7000) and local patches.
set -euo pipefail

ROOT=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
LINUX_DIR=${LINUX_DIR:-$ROOT/src/linux}
CROSS_COMPILE=${CROSS_COMPILE:-aarch64-linux-gnu-}
JOBS=${JOBS:-$(nproc)}
CONFIG=${CONFIG:-$ROOT/kernel/config-4k}
OUT=${OUT:-$ROOT/artifacts/kernel}

log() { printf '[kernel] %s\n' "$*"; }
die() { printf '[kernel] error: %s\n' "$*" >&2; exit 1; }

[ -d "$LINUX_DIR/.git" ] || die "missing $LINUX_DIR; run scripts/bootstrap.sh first"
[ -f "$CONFIG" ] || die "missing kernel config: $CONFIG"
[ -f "$ROOT/kernel/COMMIT" ] || die "missing kernel/COMMIT"

expected=$(tr -d '[:space:]' < "$ROOT/kernel/COMMIT")
actual=$(git -C "$LINUX_DIR" rev-parse HEAD)
if [ "$actual" != "$expected" ]; then
    log "warning: kernel HEAD is $actual, expected $expected"
fi

if ! command -v "${CROSS_COMPILE}gcc" >/dev/null 2>&1 &&
   [ ! -x "${CROSS_COMPILE}gcc" ]; then
    die "cross compiler not found: ${CROSS_COMPILE}gcc"
fi

for p in "$ROOT"/patches/linux/*.patch; do
    [ -e "$p" ] || continue
    if git -C "$LINUX_DIR" apply --reverse --check "$p" 2>/dev/null; then
        log "already applied: $(basename "$p")"
    elif git -C "$LINUX_DIR" apply --check "$p"; then
        git -C "$LINUX_DIR" apply "$p"
        log "applied: $(basename "$p")"
    else
        die "patch does not apply: $p"
    fi
done

log "config: $CONFIG"
cp "$CONFIG" "$LINUX_DIR/.config"

log "building Image.gz and dtbs with $CROSS_COMPILE"
make -C "$LINUX_DIR" ARCH=arm64 CROSS_COMPILE="$CROSS_COMPILE" -j"$JOBS" Image.gz dtbs

mkdir -p "$OUT"
install -m 0644 "$LINUX_DIR/arch/arm64/boot/Image.gz" "$OUT/Image.gz"
install -m 0644 "$LINUX_DIR/arch/arm64/boot/dts/apple/t7000-n56.dtb" "$OUT/t7000-n56.dtb"

log "wrote $OUT/Image.gz"
log "wrote $OUT/t7000-n56.dtb"
sha256sum "$OUT/Image.gz" "$OUT/t7000-n56.dtb"
