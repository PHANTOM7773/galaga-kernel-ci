#!/system/bin/sh
# Early boot runtime properties (before zram/network/zygote init)
resetprop persist.sys.zram_size "50%" 2>/dev/null || true
resetprop -n ro.debuggable "0" 2>/dev/null || true
