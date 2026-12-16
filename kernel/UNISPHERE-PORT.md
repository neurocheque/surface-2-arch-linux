# Porting UniSphere Systems' Surface 2 kit to mainline 7.4

Source: [UniSphere Systems, Linux on Surface 2](https://unisphere.systems/en/articles/linux-on-surface-2), kit `linux-on-surface-2-kit-1.0.0.tar.gz` (sha256 `095c5fcc…ab43`). Suggested by @neurocheque in [#1](https://github.com/sidchintamaneni/surface-2-arch-linux/issues/1).
License (kit README): **kernel patches and modules GPL-2.0, Mesa/Grate patches MIT, tools and docs MIT**. Their work targets Open-RT's 5.17-next (`grate-linux ba70522`).

| Kit part | What it does | Our 7.4 status |
|---|---|---|
| `kernel/kernel-avp5.diff`, clk-tegra114 | Clear `SUPER_CCLKG_DIVIDER` left by UEFI | ✅ Ours (`patches/unisphere_fixes.py`). On mainline the larger problem was soctherm's firmware-armed level 1 (`patches/soctherm_fw_levels.py`), now fixed: 724 → 1451 MHz |
| `kernel-avp5.diff`, panel-samsung-106hl02 | Re-enables the panel reset GPIO (Open-RT had it commented out) | Mainline `panel-samsung-ltl106hl02` already uses reset. Our panel-after-modeset bug is open; their STATUS lists the same symptom ("panel may not come back after lock") |
| `kernel-avp5.diff`, dsi.c, host1x/mipi.c | Debug-print cleanups only | N/A |
| `kernel-avp5.diff`, host1x-grate, flowctrl | Grate host1x + AVP support for their GPU/VDE stack | Later, with GPU/AVP |
| `wifi/0002` mwifiex 14.62 firmware support | SCAN_EXT off and NOT_SUPPORT tolerance for the FP62 firmware | ✅ **Applied as-is** (applies cleanly to 7.4): `patches/unisphere/0002-*.patch`, kit25 |
| `wifi/0001` mwifiex hard reset | Power-cycles the chip on a firmware hang via raw global GPIO numbers | ⏳ Do the mainline way: `reset-gpios` / `vmmc` in our `wifi_pwrseq`. This tablet: power **PK4** (output), enable **PK0** (ENW2, output); PK2 is an input on this board revision |
| `tools/surface-wifi-ps.sh` | Forces Wi-Fi power saving off | ✅ Ours (`tablet-tune`) |
| `bluetooth/*`, `tools/carve-marvell-fw.py`, `get-firmware.sh` | FP62_WIN7 firmware extraction from the Surface RT driver, `btattach` at 3 Mbaud, overlay/guard services | ⏳ UART-D DT is in (kit20+); `surface-bt` needs their carving tool + services next. Firmware itself can't be shipped |
| `modules/battery` (sbs-battery) | Standard SBS gauge at I²C 0x0b on `i2c@7000c500`, detect PJ5; tolerate a bad PEC on the serial number | ✅ DT node + PEC fix (`patches/sbs_serial_pec.py`), kit25 (test pending) |
| `modules/dvfs/surface-emc.c`, `tools/gen_emc_table.py` | EMC 408 → 792 MHz from the board's ACPI `DVF6` table (rev 0x42), downstream switching | ⏳ Their generated header isn't in the kit. Plan: convert our dumped `SSDT1` DVF6 into DT `emc-timings` for mainline `tegra114-emc` |
| `modules/dvfs/surface-cpufreq.c` | PLLX cpufreq 204–1320 MHz | N/A: we use the DFLL (`cpufreq-dt`) |
| `modules/power` (restart, poweroff, cpu-clock) | EFI reset/poweroff, skipper | ✅ Ours (EFI restart/poweroff in kernel, confirmed working) |
| `modules/dmic` | Microphones | ⏳ Next |
| `modules/avp` (+ vb2/v4l2 copies) | H.264 decode on the AVP coprocessor, `/dev/video60` | ⏳ Later; compare with mainline `tegra-vde` (has Tegra114) |
| `gpu/patches` | Grate/Mesa GLES2 fixes (64-byte pitch, 4096-index split) | ⏳ Later (userspace + host1x) |
| `camera/*`, `modules/tegra-video`, `modules/sensors` | New T114 VI/CSI, OV5693 + AR0330, libcamera | ⏳ Last (largest) |
| `modules/regdb`, `gpu-*` | Wireless regdb key, GPU stats/info/clock | Low priority |
