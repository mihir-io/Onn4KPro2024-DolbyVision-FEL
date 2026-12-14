#!/system/bin/sh
MODDIR=${0%/*}

if [ "$(getprop ro.product.board)" != jarvis ] ||
   [ "$(getprop ro.product.device)" != SNA ] ||
   [ "$(getprop ro.build.version.incremental)" != 16202347 ] ||
   [ "$(uname -r)" != 5.15.196-android14-11-gf2aa4cc3e893 ]; then
  log -t dvfel-jarvis "Unsupported device or firmware"
  exit 0
fi

[ ! -d /sys/module/dvfel ] || exit 0
i=0
while [ ! -d /sys/module/dovi_sc2_5_15_stb26 ] && [ "$i" -lt 50 ]; do
  sleep 0.2
  i=$((i + 1))
done
if ! insmod "$MODDIR/dvfel.ko" open_driver_fixed=1; then
  log -t dvfel-jarvis "Could not load dvfel"
  exit 1
fi

prepare_player_access() {
  i=0
  while [ ! -c /dev/dvfel ] && [ "$i" -lt 50 ]; do
    sleep 0.1
    i=$((i + 1))
  done
  [ -c /dev/dvfel ] && [ -r /sys/module/dvfel/version ] || return 1

  magiskpolicy --live \
    "type dvfel_jarvis_device dev_type" \
    "typeattribute dvfel_jarvis_device mlstrustedobject" \
    "type dvfel_jarvis_sysfs fs_type" \
    "typeattribute dvfel_jarvis_sysfs sysfs_type" \
    "allow untrusted_app_all dvfel_jarvis_device chr_file { getattr open read write ioctl }" \
    "allow untrusted_app_all dvfel_jarvis_sysfs file { getattr open read }" \
    "allow untrusted_app_all sysfs dir { search getattr }" &&
  chcon u:object_r:dvfel_jarvis_device:s0 /dev/dvfel &&
  chcon u:object_r:dvfel_jarvis_sysfs:s0 /sys/module/dvfel/version &&
  chmod 0666 /dev/dvfel
}

if ! prepare_player_access; then
  log -t dvfel-jarvis "Could not prepare player access"
  rmmod dvfel
  exit 1
fi
log -t dvfel-jarvis "Loaded dvfel $(cat /sys/module/dvfel/version)"
