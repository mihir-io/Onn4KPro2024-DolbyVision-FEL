#!/system/bin/sh
if [ "$(getprop ro.product.board)" != jarvis ] ||
   [ "$(getprop ro.product.device)" != SNA ] ||
   [ "$(getprop ro.build.version.incremental)" != 16202347 ] ||
   [ "$(uname -r)" != 5.15.196-android14-11-gf2aa4cc3e893 ]; then
  abort "This experimental module requires the 2024 onn 4K Pro (jarvis/SNA), firmware 16202347."
fi
ui_print "2024 onn 4K Pro (jarvis/SNA), firmware 16202347"
