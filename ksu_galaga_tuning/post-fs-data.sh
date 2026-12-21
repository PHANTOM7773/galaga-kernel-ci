#!/system/bin/sh
# Early boot runtime properties (before zram/network init)
resetprop persist.sys.zram_size "50%" 2>/dev/null || true
