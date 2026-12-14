#!/usr/bin/env bash
# Build dvfel for the 2024 onn 4K Pro, stock firmware 16202347.
set -euo pipefail

repo=$(cd "$(dirname "$0")/../.." && pwd)
: "${KERNEL_SRC:?Set KERNEL_SRC to a Linux 5.15.196 source tree with common_drivers linked in}"
: "${STOCK_DIR:?Set STOCK_DIR to the extracted 16202347 kernel and stock modules}"
build_dir=${BUILD_DIR:-"$repo/kernel/out-jarvis"}
release=5.15.196-android14-11-gf2aa4cc3e893
mkdir -p "$build_dir/dvfel"
build_dir=$(cd "$build_dir" && pwd)
module_dir=$build_dir/dvfel
make_args=(-C "$KERNEL_SRC" "O=$build_dir" ARCH=arm64 LLVM=1 "KERNELRELEASE=$release")

python3 -I "$repo/kernel/tools/stock_image_symvers.py" "$STOCK_DIR/Image" \
    "$STOCK_DIR/kernel-symbols.txt" "$STOCK_DIR"/vendor-modules/*.ko > "$build_dir/jarvis.symvers"

cp "$STOCK_DIR/kernel.config" "$build_dir/.config"
make "${make_args[@]}" -j"${JOBS:-4}" olddefconfig modules_prepare
grep -Fxq "#define UTS_RELEASE \"$release\"" "$build_dir/include/generated/utsrelease.h"

cp "$repo"/src/fel/onn/* "$module_dir/"
cat > "$module_dir/Kbuild" <<'EOF'
obj-m := dvfel.o
dvfel-y := dvfel_s7d.o
ccflags-y += -I$(srctree)/common_drivers/include -DDVFEL_JARVIS_SC2
EOF
make "${make_args[@]}" -j"${JOBS:-4}" "M=$module_dir" \
    "KBUILD_EXTRA_SYMBOLS=$build_dir/jarvis.symvers" modules

python3 -I "$repo/kernel/tools/verify_versions.py" "$module_dir/dvfel.ko" "$build_dir/jarvis.symvers"
llvm-strip --strip-debug -o "$repo/dist/dvfel-jarvis-16202347.ko" "$module_dir/dvfel.ko"
sha256sum "$repo/dist/dvfel-jarvis-16202347.ko"
