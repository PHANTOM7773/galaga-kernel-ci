#!/usr/bin/env bash
set -euo pipefail

if [[ $# -lt 1 || $# -gt 2 ]]; then
  echo "Usage: $0 /path/to/Image.lz4 [/path/to/out_boot.img]" >&2
  exit 1
fi

KERNEL_LZ4="$1"
BASE="/Users/yps/dev/port/port-okay"
STOCK_BOOT="$BASE/stock_NOS_cmf_phone_2_pro/boot.img"
OUT_BOOT="${2:-$BASE/port-for-galaga/boot-galaga-ksun.img}"
MAGISKBOOT="/Users/yps/.gemini/antigravity-cli/brain/63ed7c5f-3f82-4a23-951a-64b47afb92d6/scratch/tools/magiskboot"
AVBTOOL="$BASE/mysticgsi/tools/avb/avbtool.py"
AVB_KEY="$BASE/mysticgsi/tools/avb/testkey_rsa2048.pem"

TMPD="$(mktemp -d)"
trap 'rm -rf "$TMPD"' EXIT

cp "$STOCK_BOOT" "$TMPD/stock_boot.img"
(
  cd "$TMPD"
  "$MAGISKBOOT" unpack -h stock_boot.img
  cp "$KERNEL_LZ4" kernel
  "$MAGISKBOOT" repack stock_boot.img boot_new.img
)

python3 "$AVBTOOL" erase_footer --image "$TMPD/boot_new.img" 2>/dev/null || true
python3 "$AVBTOOL" add_hash_footer \
  --image "$TMPD/boot_new.img" \
  --partition_size 67108864 \
  --partition_name boot \
  --algorithm SHA256_RSA2048 \
  --key "$AVB_KEY" \
  --prop "com.android.build.boot.os_version:14" \
  --prop "com.android.build.boot.fingerprint:alps/Galaga_mgvi_64_64only_ww_armv82/mgvi_64_64only_ww_armv82:14/UP1A.231005.007/2512182326:user/release-keys" \
  --prop "com.android.build.boot.security_patch:2025-06-05"

mv "$TMPD/boot_new.img" "$OUT_BOOT"
python3 "$AVBTOOL" info_image --image "$OUT_BOOT"
echo "Ready: $OUT_BOOT"
