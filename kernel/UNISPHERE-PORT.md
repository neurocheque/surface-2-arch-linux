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
| `wifi/0001` mwifiex hard reset | Power-cycles the chip on a firmware hang via raw global GPIO numbers | 🟡 Done the mainline way: `reset-gpios` = PK4 + PK0 in `wifi_pwrseq` (`-test.dts`). A forced reset reloads firmware in 2 s and re-associates, but the link wasn't stable afterwards (cmd timeout). Not on by default |
| `tools/surface-wifi-ps.sh` | Forces Wi-Fi power saving off | ✅ Ours (`tablet-tune`) |
| `bluetooth/*`, `tools/carve-marvell-fw.py`, `get-firmware.sh` | FP62_WIN7 firmware extraction from the Surface RT driver, `btattach` at 3 Mbaud | ⛔ Needs `mwls97w8arm.sys` from a first-gen **Surface RT** image (this tablet's eMMC has no Windows left, and the Surface 2 firmware doesn't work with mwifiex). UART-D is in the DT; `surface-bt` is ready |
| `modules/battery` (sbs-battery) | SBS gauge at I²C 0x0b on `i2c@7000c500`, detect PJ5; bad PEC on the serial number | ✅ Works (kit26+): DT node, PEC fix (`sbs_serial_pec.py`), **and the bus at 100 kHz** (it NAKs at 400 kHz) |
| `modules/dvfs/surface-emc.c`, `tools/gen_emc_table.py` | EMC 408 → 792 MHz from the board's ACPI `DVF6` table (rev 0x42), downstream switching | ⏳ Their generated header isn't in the kit. Plan: convert our dumped `SSDT1` DVF6 into DT `emc-timings` for mainline `tegra114-emc` |
| `modules/dvfs/surface-cpufreq.c` | PLLX cpufreq 204–1320 MHz | N/A: we use the DFLL (`cpufreq-dt`) |
| `modules/power` (restart, poweroff, cpu-clock) | EFI reset/poweroff, skipper | ✅ Ours (EFI restart/poweroff in kernel, confirmed working) |
| `modules/dmic` | Microphones | ✅ Mainline way: `gpio-cfg` on the codec + `DMICDAT` route + CLKOUT2 divider (`wm8962_dmic_clkout2.py`). Captures real audio with `Input Mode` = Digital |
| `modules/avp` (+ vb2/v4l2 copies) | H.264 on the AVP coprocessor (High profile), `/dev/video60` | 🟡 Mainline `tegra-vde` already decodes Baseline/Main CAVLC to 1080p, bit-exact (found and fixed a mainline locking bug: `patches/upstream/0007`). High/CABAC needs NVIDIA's L4T AVP firmware |
| `gpu/patches` | Grate/Mesa GLES2 fixes | ✅ Series applied on grate-driver/mesa `22.2.4` (0001–0025 + 0028; 0026 is inside 0025; 0029 overlaps 0028 and needs the missing 0027), plus a glibc 2.41 `once_flag` fix. Renders correctly on mainline's render-only tegra-drm with `CONFIG_TEGRA_HOST1X_FIREWALL` off; `tools/gputest.c` |
| `camera/*`, `modules/tegra-video`, `modules/sensors` | T114 VI/CSI, OV5693 + AR0330, libcamera | ✅ Both sensors stream raw frames. T114 added to mainline's staging `tegra20.c` (`tegra114_vi.py`: CSI-B on CIL-C, external MIPI cal), OV5693 24 MHz PLL (`ov5693_24mhz.py`), their AR0330 driver updated to 7.4 (`ar0330_driver.py`), MCLK through `csus` in DT (no helper module). Open: RAW10 unpack, rear full-res, libcamera |
| `modules/regdb`, `gpu-*` | Wireless regdb key, GPU stats/info/clock | Low priority |
