#!/system/bin/sh
# Wait until boot finishes so vendor/ColorOS init does not overwrite values
while [ "$(getprop sys.boot_completed)" != "1" ]; do
  sleep 2
done
sleep 5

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
