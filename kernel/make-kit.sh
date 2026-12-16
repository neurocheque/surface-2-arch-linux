#!/bin/bash
# Build a mainline test kit for the Surface 2:  make-kit.sh <linux-src> [outdir]
# Produces boot-safe.efi / boot-fast.efi, the two DTBs, modules.tar and kswitch.
set -euo pipefail
K=$(cd "${1:?linux source dir}" && pwd); OUT=$(mkdir -p "${2:-kit}" && cd "${2:-kit}" && pwd)
HERE=$(cd "$(dirname "$0")" && pwd)
export ARCH=arm CROSS_COMPILE=${CROSS_COMPILE:-arm-linux-gnueabihf-}
J=$(( $(nproc) + 1 ))
BASE="quiet loglevel=4 panic=15 root=/dev/mmcblk0p2 rootwait rw console=tty1 cpuidle.off=1 clk_ignore_unused pd_ignore_unused regulator_ignore_unused"

"$HERE/patches/apply.sh" "$K"
cp "$HERE"/dts/tegra114-microsoft-surface-2*.dts "$K/arch/arm/boot/dts/nvidia/"
grep -q microsoft-surface-2.dtb "$K/arch/arm/boot/dts/nvidia/Makefile" || \
  sed -i 's/^\(\s*\)tegra114-asus-tf701t.dtb \\/&\n\1tegra114-microsoft-surface-2.dtb \\\n\1tegra114-microsoft-surface-2-dfll.dtb \\\n\1tegra114-microsoft-surface-2-drm.dtb \\/' "$K/arch/arm/boot/dts/nvidia/Makefile"

cd "$K"
[ -f .config ] || make tegra_defconfig
scripts/kconfig/merge_config.sh -m .config "$HERE/surface2.config" >/dev/null
./scripts/config --set-str LOCALVERSION "-surface2" --disable LOCALVERSION_AUTO --enable STAGING --enable DRM_TEGRA --enable DRM_TEGRA_STAGING

build() {  # $1 = dtb name on the ESP, $2 = output efi name
	./scripts/config --set-str CMDLINE "dtb=$1 $BASE"
	make olddefconfig >/dev/null
	make -j$J zImage
	cp arch/arm/boot/zImage "$OUT/$2"
}
build s2-mainline-dfll.dtb boot-fast.efi
build s2-mainline.dtb      boot-safe.efi      # leaves the tree configured for "safe"
make -j$J modules nvidia/tegra114-microsoft-surface-2.dtb nvidia/tegra114-microsoft-surface-2-dfll.dtb
cp arch/arm/boot/dts/nvidia/tegra114-microsoft-surface-2.dtb      "$OUT/s2-mainline.dtb"
cp arch/arm/boot/dts/nvidia/tegra114-microsoft-surface-2-dfll.dtb "$OUT/s2-mainline-dfll.dtb"
rm -rf "$OUT/stage"; make INSTALL_MOD_PATH="$OUT/stage/usr" INSTALL_MOD_STRIP=1 modules_install >/dev/null
rm -f "$OUT"/stage/usr/lib/modules/*/build
tar -C "$OUT/stage" -cf "$OUT/modules.tar" usr; rm -rf "$OUT/stage"
# boot-drm.efi: same kernel + the panel driver, with the display DT (DCs on). The base DTs keep the
# DCs disabled, so there tegra-drm is render-only and simpledrm keeps the screen.
make -j$J nvidia/tegra114-microsoft-surface-2-drm.dtb
cp arch/arm/boot/dts/nvidia/tegra114-microsoft-surface-2-drm.dtb "$OUT/s2-mainline-drm.dtb"
./scripts/config --enable STAGING --enable DRM_TEGRA --enable DRM_TEGRA_STAGING --enable DRM_PANEL_SAMSUNG_LTL106HL02 --set-str CMDLINE "dtb=s2-mainline-drm.dtb $BASE"
make olddefconfig >/dev/null; make -j$J zImage; cp arch/arm/boot/zImage "$OUT/boot-drm.efi"
./scripts/config --disable DRM_PANEL_SAMSUNG_LTL106HL02 --set-str CMDLINE "dtb=s2-mainline.dtb $BASE"
make olddefconfig >/dev/null
cp "$HERE/kswitch" "$OUT/"
cp .config "$OUT/config"
( cd "$OUT" && sha256sum boot-*.efi *.dtb modules.tar > SHA256SUMS )
echo "kit ready in $OUT ($(make -s kernelrelease))"
