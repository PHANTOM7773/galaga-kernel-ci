#!/system/bin/sh
# Early boot runtime properties (before zram/network/zygote init)
MODDIR="${0%/*}"

resetprop persist.sys.zram_size "50%" 2>/dev/null || true
resetprop -n ro.debuggable "0" 2>/dev/null || true
resetprop -n persist.sys.sensor.disable.fusion_phone_prox "true" 2>/dev/null || true
resetprop -n persist.adb.tcp.port "5555" 2>/dev/null || true

# Dedicated tmpfs for optional labeled overlay bind-mounts (avoids adb_data_file denials)
if [ -d "$MODDIR/overlay" ] || [ -f "$MODDIR/system_ext/priv-app/SystemUI/SystemUI.apk" ]; then
    OV="/dev/galaga_ov"
    mkdir -p "$OV"
    mount -t tmpfs tmpfs "$OV" 2>/dev/null || true
    chown 0:0 "$OV"
    chmod 755 "$OV"
    chcon u:object_r:vendor_file:s0 "$OV" 2>/dev/null || true

    bind_ov_file() {
        src="$1"
        dst="$2"
        ctx="$3"
        mode="$4"
        bn="${src##*/}"
        [ -f "$src" ] && [ -e "$dst" ] || return 0
        cp -f "$src" "$OV/$bn" 2>/dev/null || return 0
        chown 0:0 "$OV/$bn" 2>/dev/null || true
        chmod "$mode" "$OV/$bn" 2>/dev/null || true
        chcon "$ctx" "$OV/$bn" 2>/dev/null || true
        mount -o bind "$OV/$bn" "$dst" 2>/dev/null || true
    }

    if [ -f "$MODDIR/overlay/multimedia_display_brightness_config.xml" ]; then
        bind_ov_file "$MODDIR/overlay/multimedia_display_brightness_config.xml" /my_product/vendor/etc/multimedia_display_brightness_config.xml u:object_r:system_file:s0 644
    fi
    if [ -f "$MODDIR/overlay/powercontable.xml" ]; then
        bind_ov_file "$MODDIR/overlay/powercontable.xml" /vendor/etc/powercontable.xml u:object_r:vendor_configs_file:s0 644
    fi
    if [ -f "$MODDIR/system_ext/priv-app/SystemUI/SystemUI.apk" ] && ! grep -q "/system_ext/priv-app/SystemUI/SystemUI.apk" /proc/mounts 2>/dev/null; then
        mount -o bind "$MODDIR/system_ext/priv-app/SystemUI/SystemUI.apk" /system_ext/priv-app/SystemUI/SystemUI.apk 2>/dev/null || true
    fi
fi

# Early SUSFS stealth configuration (runs before zygote starts)
SUSFS="/data/adb/ksu/bin/ksu_susfs"
if [ -x "$SUSFS" ]; then
    "$SUSFS" hide_sus_mnts_for_non_su_procs 1 2>/dev/null || true
    "$SUSFS" enable_avc_log_spoofing 1 2>/dev/null || true
    "$SUSFS" set_uname "6.1.134-android14-11-g8dc7d7757edd-ab13492451" "#1 SMP PREEMPT Tue Nov 18 14:22:00 UTC 2025" 2>/dev/null || true
    if [ -r /proc/bootconfig ]; then
        sed 's/androidboot\.verifiedbootstate = "orange"/androidboot.verifiedbootstate = "green"/' /proc/bootconfig > /data/adb/ksu/fake_bootconfig 2>/dev/null || true
        chmod 644 /data/adb/ksu/fake_bootconfig 2>/dev/null || true
        [ -s /data/adb/ksu/fake_bootconfig ] && "$SUSFS" set_cmdline_or_bootconfig /data/adb/ksu/fake_bootconfig 2>/dev/null || true
    fi
    "$SUSFS" add_sus_path /data/adb 2>/dev/null || true
    "$SUSFS" add_sus_path /system/bin/nothing_overlay 2>/dev/null || true
    "$SUSFS" add_sus_path /system/bin/nothing_overlay/android.hardware.vibrator-service.mediatek 2>/dev/null || true
fi
