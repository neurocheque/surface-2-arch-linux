#!/bin/bash
# Apply the Surface 2 local patches to a kernel tree:  apply.sh <linux-src>
set -e
K=${1:?linux source dir}; P=$(cd "$(dirname "$0")" && pwd)

# Resolve globs before git changes directory. Never let a failed git apply
# hide on the left of && (where Bash ignores set -e).
apply_once() {
  local dir=$1
  shift
  # For a kernel tarball unpacked inside this repo, git otherwise finds
  # the outer checkout and silently skips all paths, even in reverse checks.
  local GIT_CEILING_DIRECTORIES
  GIT_CEILING_DIRECTORIES=$(cd "$K" && cd -P .. && pwd -P)
  export GIT_CEILING_DIRECTORIES
  if (( $# != 1 )) || [[ ! -f $1 ]]; then
    echo "Expected exactly one patch, got: $*" >&2
    exit 1
  fi
  local patch=$1
  local -a args=()
  if [[ -n $dir ]]; then args+=(--directory="$dir"); fi
  if git -C "$K" apply -R --check "${args[@]}" "$patch" 2>/dev/null; then
    echo "${patch##*/} already applied"
  else
    git -C "$K" apply "${args[@]}" "$patch"
    echo "${patch##*/} applied"
  fi
}

cp "$P/i2c-hotplug-gpio.c" "$K/drivers/i2c/muxes/"
grep -q I2C_HOTPLUG_GPIO "$K/drivers/i2c/muxes/Makefile" || \
  sed -i 's/^obj-$(CONFIG_I2C_MUX_GPIO)/obj-$(CONFIG_I2C_HOTPLUG_GPIO)\t+= i2c-hotplug-gpio.o\n&/' "$K/drivers/i2c/muxes/Makefile"
grep -q I2C_HOTPLUG_GPIO "$K/drivers/i2c/muxes/Kconfig" || \
  sed -i 's/^config I2C_MUX_GPIO$/config I2C_HOTPLUG_GPIO\n\ttristate "Hot-plugged I2C bus detected by GPIO"\n\tdepends on GPIOLIB \&\& OF\n\thelp\n\t  Hot-plugged I2C devices with presence detected by a GPIO\n\t  (ASUS Transformer dock, Microsoft Surface RT\/2 Type Cover).\n\nconfig I2C_MUX_GPIO/' "$K/drivers/i2c/muxes/Kconfig"
# Surface RT/2 Type Cover answers at 7-bit address 0x00 (the general call
# address), which the I2C core normally refuses. Allow it for DT-described clients.
grep -q 'surface: allow 0x00' "$K/drivers/i2c/i2c-core-base.c" || \
  sed -i 's|\t\t/\* 7-bit address, reject the general call address \*/\n||; s|\t\tif (addr == 0x00 \|\| addr > 0x7f)|\t\t/* surface: allow 0x00 (Type Cover) */\n\t\tif (addr > 0x7f)|' "$K/drivers/i2c/i2c-core-base.c"

# The EFI stub ignores dtb= unless it can confirm Secure Boot is off. On the Surface 2 the
# Yahallo jailbreak disables it from TrustZone, and the stub may not see that, so it boots
# with an EMPTY device tree (silent black screen). Always honour dtb= in this tree.
python3 - "$K/drivers/firmware/efi/libstub/fdt.c" <<'PY'
import sys
p = sys.argv[1]; s = open(p).read()
old = "\tif (!IS_ENABLED(CONFIG_EFI_ARMSTUB_DTB_LOADER) ||\n\t    efi_get_secureboot() != efi_secureboot_mode_disabled) {"
new = "\tif (!IS_ENABLED(CONFIG_EFI_ARMSTUB_DTB_LOADER)) {\t/* surface: dtb= even if Secure Boot state is unknown */"
if 'surface: dtb=' not in s:
    assert old in s, 'fdt.c: secure boot check not found'
    s = s.replace(old, new); open(p, 'w').write(s)
PY
echo "stub patch applied"
# Surface RT/2 boot through Windows' UEFI: Linux runs NON-SECURE under Microsoft's TrustZone
# monitor. tegra_init_early() writes the EVP CPU reset vector and SB_CTRL (secure-only
# registers): that faults instantly, before any console (silent hang after "Exiting boot
# services"). Skip it on these machines. Secondary CPUs need a firmware method instead
# (Open-RT uses Surface-specific smp_ops); until that's ported, boot with nosmp.
python3 - "$K/arch/arm/mach-tegra/tegra.c" <<'PY'
import sys
p = sys.argv[1]; s = open(p).read()
old = "\tof_register_trusted_foundations();\n\ttegra_cpu_reset_handler_init();"
new = ("\tof_register_trusted_foundations();\n"
       "\t/* surface: non-secure under Windows' TrustZone, EVP/SB_CTRL writes fault */\n"
       "\tif (of_machine_is_compatible(\"microsoft,surface-2\") ||\n"
       "\t    of_machine_is_compatible(\"microsoft,surface-rt\"))\n"
       "\t\treturn;\n"
       "\ttegra_cpu_reset_handler_init();")
if 'surface: non-secure' not in s:
    assert old in s, 'tegra.c: tegra_init_early not found'
    s = s.replace(old, new); open(p, 'w').write(s)
PY
echo "tegra TrustZone patch applied"
# The Tegra114 clock init table re-parents DISP1/DISP2 and the DSI LP clocks to PLL_P at
# boot. On the Surface 2 the display runs on the UEFI framebuffer (efifb), which the
# firmware set up on PLL_D: re-parenting it mid-scanout garbles the screen, then it goes
# black. Leave the display clocks exactly as the firmware configured them.
python3 - "$K/drivers/clk/tegra/clk-tegra114.c" <<'PY'
import sys, re
p = sys.argv[1]; s = open(p).read()
if 'surface: keep firmware display clocks' not in s:
    n = 0
    for c in ('DISP1', 'DISP2', 'DSIALP', 'DSIBLP'):
        s, k = re.subn(r'\n\t\{ TEGRA114_CLK_%s, TEGRA114_CLK_PLL_P, [0-9]+, 0 \},' % c, '', s); n += k
    assert n == 4, 'clk-tegra114.c: expected 4 display clock entries, found %d' % n
    s = s.replace('static struct tegra_clk_init_table init_table[] __initdata = {',
                  '/* surface: keep firmware display clocks (DISP1/2, DSIA/B LP removed) */\n'
                  'static struct tegra_clk_init_table init_table[] __initdata = {', 1)
    open(p, 'w').write(s)
PY
echo "display clock patch applied"
# Secondary CPUs on Surface RT/2: ACPI parking protocol (no secure registers needed).
cp "$P/platsmp-surface.c" "$K/arch/arm/mach-tegra/"
grep -q platsmp-surface "$K/arch/arm/mach-tegra/Makefile" || echo 'obj-$(CONFIG_SMP)			+= platsmp-surface.o' >> "$K/arch/arm/mach-tegra/Makefile"
python3 - "$K/arch/arm/mach-tegra/tegra.c" <<'PY'
import sys
p = sys.argv[1]; s = open(p).read()
if 'tegra_surface_smp_init' not in s:
    s = s.replace('DT_MACHINE_START(TEGRA_DT,', 'bool tegra_surface_smp_init(void);\n\nDT_MACHINE_START(TEGRA_DT,', 1)
    s = s.replace('\t.smp\t\t= smp_ops(tegra_smp_ops),', '\t.smp\t\t= smp_ops(tegra_smp_ops),\n\t.smp_init\t= smp_init_ops(tegra_surface_smp_init),', 1)
    assert 'smp_init_ops(tegra_surface_smp_init)' in s, 'tegra.c: machine desc not patched'
    open(p, 'w').write(s)
PY
echo "surface SMP (parking protocol) applied"
# Tegra114 init_table sets PLL_A to 564.48 MHz (like Tegra30), but the Tegra114 PLL_A
# frequency table has no entry for it: clk_set_rate fails (WARN in tegra_init_from_table),
# PLL_A never locks and the sound card can't probe. Add the Tegra30 entries (same PLL).
python3 - "$K/drivers/clk/tegra/clk-tegra114.c" <<'PY'
import sys
p = sys.argv[1]; s = open(p).read()
old = "static struct tegra_clk_pll_freq_table pll_a_freq_table[] = {\n"
if '564480000, 294' not in s:
    assert old in s, 'clk-tegra114.c: pll_a_freq_table not found'
    s = s.replace(old, old + "\t{  9600000, 564480000, 294,  5, 1, 4 },\n\t{  9600000, 552960000, 288,  5, 1, 4 },\n", 1)
    open(p, 'w').write(s)
PY
echo "PLL_A 564.48/552.96 MHz entries applied"
# PLL_A's input is pll_p_out1. Tegra bootloaders leave it at 9.6 MHz and running; the
# Surface UEFI does not (it's off or at another rate), so PLL_A can't match a table entry
# and never locks. Program and enable pll_p_out1 = 9.6 MHz before PLL_A in the init table.
python3 - "$K/drivers/clk/tegra/clk-tegra114.c" <<'PY2'
import sys
p = sys.argv[1]; s = open(p).read()
old = "\t{ TEGRA114_CLK_PLL_A, TEGRA114_CLK_CLK_MAX, 564480000, 0 },\n"
if 'TEGRA114_CLK_PLL_P_OUT1, TEGRA114_CLK_CLK_MAX, 9600000' not in s:
    assert old in s, 'clk-tegra114.c: PLL_A init entry not found'
    s = s.replace(old, "\t{ TEGRA114_CLK_PLL_P_OUT1, TEGRA114_CLK_CLK_MAX, 9600000, 1 },\n" + old, 1)
    open(p, 'w').write(s)
PY2
echo "pll_p_out1 9.6 MHz init applied"
# wm8962: configure_bclk() turned SYSCLK off behind DAPM (silent DAC, "DC servo timed out").
# Apply the exact patch sent upstream (patches/upstream/0003-ASoC-wm8962-*.patch).
apply_once "" "$P"/upstream/0003-ASoC-wm8962-*.patch
# tegra-vde: cross-task mutex unlock fix (patches/upstream/0007-*).
apply_once "" "$P"/upstream/0007-media-tegra-vde-*.patch
# Power-off: arm32 never registers the EFI power-off handler (efi_poweroff_required() is
# __weak false), and the Palmas PMIC power-off doesn't work under the Surface's TrustZone ->
# "reboot: Power down" then hang with RCU stalls. Reboot already uses EFI ResetSystem, so use
# EfiResetShutdown for power-off too.
grep -q efi_poweroff_required "$K/arch/arm/kernel/efi.c" || cat >> "$K/arch/arm/kernel/efi.c" <<'C'

bool efi_poweroff_required(void)
{
	return efi_enabled(EFI_RUNTIME_SERVICES);
}
C
echo "efi poweroff applied"
# Surface 2 / LTL106HL02: after any modeset following boot (xrandr rotate, DPMS) the panel stays
# black although DSI/DC registers are identical to the working state -> the panel does not come
# back from display-off/sleep-in (+ reset). Keep the panel running across modesets: only the first
# prepare initialises it, unprepare leaves it on (backlight still turns off). Experimental.
python3 - "$K/drivers/gpu/drm/panel/panel-samsung-ltl106hl02.c" <<'PY4'
import sys
p=sys.argv[1]; s=open(p).read()
if "s2_keep_on" in s: sys.exit(0)
a="static int samsung_ltl106hl02_prepare(struct drm_panel *panel)\n{\n"
b="static int samsung_ltl106hl02_unprepare(struct drm_panel *panel)\n{\n"
assert s.count(a)==1 and s.count(b)==1, "ltl106hl02 pattern"
s=s.replace(a, "static bool s2_keep_on_done;\n\n"+a+"\tif (s2_keep_on_done)\n\t\treturn 0;\n\ts2_keep_on_done = true;\n",1)
s=s.replace(b, b+"\tif (s2_keep_on_done)\n\t\treturn 0;\n",1)
open(p,'w').write(s)
PY4
echo "ltl106hl02 keep-on applied"
python3 "$(dirname "$0")/unisphere_fixes.py" "$K"
# UniSphere's own mwifiex patch for the Windows RT FP62 firmware (GPL-2.0, applies to 7.4 as-is)
apply_once drivers/net/wireless/marvell/mwifiex "$P"/unisphere/0002-wifi-mwifiex-*.patch
python3 "$(dirname "$0")/efi_restart.py" "$K"
python3 "$(dirname "$0")/soctherm_fw_levels.py" "$K"
python3 "$(dirname "$0")/speedo114.py" "$K"
python3 "$(dirname "$0")/sbs_serial_pec.py" "$K"
python3 "$(dirname "$0")/wm8962_dmic_clkout2.py" "$K"
python3 "$(dirname "$0")/tegra114_vi.py" "$K"
python3 "$(dirname "$0")/ov5693_24mhz.py" "$K"
python3 "$(dirname "$0")/ar0330_driver.py" "$K"
echo "patches applied"
