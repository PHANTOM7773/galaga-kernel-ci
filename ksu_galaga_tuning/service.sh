#!/system/bin/sh
# Wait until boot finishes so vendor/ColorOS init does not overwrite values
while [ "$(getprop sys.boot_completed)" != "1" ]; do
  sleep 2
done
sleep 5

# Enforce runtime proximity false-trigger mitigation & wireless ADB port
resetprop persist.sys.sensor.disable.fusion_phone_prox true 2>/dev/null || true
setprop service.adb.tcp.port 5555 2>/dev/null || true
if [ -f "${0%/*}/overlay/android.hardware.vibrator-service.mediatek" ]; then
  setprop ctl.restart vendor.vibrator-default 2>/dev/null || true
fi

# If module overrides SystemUI.apk, ensure ReZygisk/KSU never unmounts it from SystemUI UID 10153
MODDIR="${0%/*}"
if [ -f "$MODDIR/system_ext/priv-app/SystemUI/SystemUI.apk" ]; then
  [ -x /data/adb/ksud ] && /data/adb/ksud profile set com.android.systemui 10153 false false false 2>/dev/null || true
  for perm in android.permission.BLUETOOTH_CONNECT android.permission.BLUETOOTH_SCAN android.permission.BLUETOOTH_ADVERTISE android.permission.READ_CONTACTS android.permission.READ_PHONE_STATE; do
    pm grant com.android.systemui "$perm" 2>/dev/null || true
  done
fi

# 1. Unlock EAS uclamp floors & latency sensitivity for UI/render cgroups
for grp in top-app display foreground_window; do
  dir="/dev/cpuctl/$grp"
  if [ -d "$dir" ]; then
    echo 10 > "$dir/cpu.uclamp.min" 2>/dev/null || true
    echo 1 > "$dir/cpu.uclamp.latency_sensitive" 2>/dev/null || true
  fi
done
if [ -d /dev/cpuctl/multimedia ]; then
  echo 5 > /dev/cpuctl/multimedia/cpu.uclamp.min 2>/dev/null || true
  echo 1 > /dev/cpuctl/multimedia/cpu.uclamp.latency_sensitive 2>/dev/null || true
fi

# 2. Enforce TCP BBRv3 (or BBR fallback) if compiled into kernel
if grep -qw bbr3 /proc/sys/net/ipv4/tcp_available_congestion_control 2>/dev/null; then
  echo bbr3 > /proc/sys/net/ipv4/tcp_congestion_control 2>/dev/null || true
elif grep -qw bbr /proc/sys/net/ipv4/tcp_available_congestion_control 2>/dev/null; then
  echo bbr > /proc/sys/net/ipv4/tcp_congestion_control 2>/dev/null || true
fi

# 3. Re-assert balanced VM, ADIOS I/O scheduler (if built), & UFS read_ahead
echo 40 > /proc/sys/vm/swappiness 2>/dev/null || true
for q in /sys/block/sda/queue /sys/block/dm-*/queue; do
  [ -w "$q/scheduler" ] && grep -qw adios "$q/scheduler" 2>/dev/null && echo adios > "$q/scheduler" 2>/dev/null || true
  [ -w "$q/read_ahead_kb" ] && echo 128 > "$q/read_ahead_kb" 2>/dev/null || true
done

# 4. Keep O-Haptics synced & avoid lockscreen notifications overlapping UDFPS
if [ "$(settings get system haptic_feedback_enabled 2>/dev/null)" = "1" ]; then
  settings put secure haptic_feedback_enabled 1 2>/dev/null || true
fi
if [ "$(settings get secure fingerprint_overlay_notification 2>/dev/null)" = "null" ]; then
  settings put secure fingerprint_overlay_notification 0 2>/dev/null || true
fi

# 5. Enforce ADB auth lock once adb_keys are present & keep SUSFS stealth maps active
if [ -s /data/misc/adb/adb_keys ] && [ -x /data/adb/ksud ]; then
  /data/adb/ksud resetprop -n ro.adb.secure 1 2>/dev/null || true
fi
SUSFS="/data/adb/ksu/bin/ksu_susfs"
if [ -x "$SUSFS" ]; then
  "$SUSFS" hide_sus_mnts_for_non_su_procs 1 2>/dev/null || true
  "$SUSFS" add_sus_path /data/adb 2>/dev/null || true
  "$SUSFS" add_sus_path /system/bin/nothing_overlay 2>/dev/null || true
  "$SUSFS" add_sus_path /system/bin/nothing_overlay/android.hardware.vibrator-service.mediatek 2>/dev/null || true
  for lib in \
    /data/adb/modules/rezygisk/lib64/libzygisk.so \
    /data/adb/modules/tricky_store/zygisk/arm64-v8a.so \
    /data/adb/modules/tricky_store/zygisk/armeabi-v7a.so \
    /data/adb/modules/tricky_store/libTEESimulator.so \
    /data/adb/modules/tricky_store/libcertgen.so; do
    [ -e "$lib" ] && "$SUSFS" add_sus_map "$lib" 2>/dev/null || true
  done
fi
