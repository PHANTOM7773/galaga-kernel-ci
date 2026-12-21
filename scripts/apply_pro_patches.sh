#!/usr/bin/env bash
set -euo pipefail

KERNEL_DIR="${1:?Usage: apply_pro_patches.sh <kernel-6.1-dir> <patches-dir>}"
PATCH_DIR="${2:?Usage: apply_pro_patches.sh <kernel-6.1-dir> <patches-dir>}"
KERNEL_DIR="$(cd "$KERNEL_DIR" && pwd)"
PATCH_DIR="$(cd "$PATCH_DIR" && pwd)"

if [ ! -d "$KERNEL_DIR/.git" ] && [ ! -f "$KERNEL_DIR/Makefile" ]; then
  echo "ERROR: Invalid kernel dir: $KERNEL_DIR" >&2
  exit 1
fi

count=0
for p in $(LC_ALL=C ls "$PATCH_DIR"/*.patch | sort); do
  echo "Applying $(basename "$p")..."
  git -C "$KERNEL_DIR" apply --whitespace=nowarn --exclude=arch/arm64/configs/gki_defconfig "$p"
  count=$((count + 1))
done
echo "Successfully applied $count curated patches to $KERNEL_DIR"
