# Upstream patch tracker

The local kernel changes in `patches/apply.sh` and `dts/`, and what each would take to go upstream.
Status values: **todo**, **ready** (verified on hardware, patch written), **sent**, **merged**, or **local-only** (Surface-specific hack, not for upstream as is).

## Real mainline bugs (generic, not Surface-specific)

| # | Area | Bug | Fix | Verified | Status |
|---|------|-----|-----|----------|--------|
| 1 | `sound/soc/codecs/wm8962.c` | `wm8962_configure_bclk()` enables SYSCLK on its own to read DSPCLK_DIV, then turns it off whenever bias != ON, even if DAPM already had SYSCLK on (e.g. forced by `wm8962_mic_detect()`). SYSCLK ends up off behind DAPM's back: DC servo timed out, silent DAC/ADC. | Only switch SYSCLK off if this function was the one that switched it on. | Yes: kit14, and the exact upstream patch on kit21 (SYSCLK on, PCM running, 0 DC servo timeouts, audible). | v1 **sent** 2026-12-16. Sashiko AI review: race with DAPM, since `hw_params` calls it without the DAPM mutex. **v2** takes the DAPM mutex in `hw_params` (`patches/upstream/0003-...-v2.patch`): build/test pending, then send. |
| 2 | `drivers/clk/tegra/clk-tegra114.c` | The init table sets PLL_A to 564.48 MHz, but the Tegra114 `pll_a_freq_table` has no 564480000 entry, so clk_set_rate fails and PLL_A never locks. | Add the Tegra30 entries `{9600000, 564480000, 294, 5, 1, 4}` and `{9600000, 552960000, 288, 5, 1, 4}`. | Yes (kit13: card probes, PLL_A locks). | todo |
| 3 | `drivers/clk/tegra/clk-tegra114.c` | PLL_A's parent pll_p_out1 is never programmed by the kernel; it relies on the bootloader leaving it at 9.6 MHz. Non-NVIDIA bootloaders (Surface UEFI) don't. | Add `{ TEGRA114_CLK_PLL_P_OUT1, TEGRA114_CLK_CLK_MAX, 9600000, 1 }` before PLL_A in the init table (Tegra30 does the same). | Yes (kit13). | todo |
| 4 | `arch/arm/kernel/efi.c` | arm32 never registers the EFI power-off handler (`efi_poweroff_required()` stays the `__weak` false). On machines whose only working power-off is EFI ResetSystem, shutdown hangs at "reboot: Power down" with RCU stalls. | Implement `efi_poweroff_required()` on ARM, returning `efi_enabled(EFI_RUNTIME_SERVICES)`. arm64 has the same question; check what it does. Expect discussion about priority vs. PSCI/PMIC handlers. | Yes: kit15 shuts down cleanly. | ready |
| 4b | `arch/arm/kernel/efi.c` | arm32 never restarts through EFI ResetSystem (arm64 calls `efi_reboot()` from `machine_restart()`). On the Surface 2, restart falls through to the Tegra PMC soft-reset, and the tablet often stays off until the power button is pressed. | Register an EFI ResetSystem restart handler at `SYS_OFF_PRIO_FIRMWARE` when runtime services are available (`patches/efi_restart.py`). Natural companion to #4. | Yes: a restart issued by kit22 came back without the power button (old kernel needed it). | ready |
| 4c | `drivers/thermal/tegra/soctherm.c` | Hardware throttle levels not programmed from DT keep whatever the bootloader left. The Surface 2 UEFI arms level 1 as a LIGHT CPU throttle at 30 C, so the CPU sits at 50% permanently (`SUPER_CCLKG_DIVIDER` 0x40007fff). | Disarm levels 1..3 in `soctherm_init()` before the DT trips are programmed (`patches/soctherm_fw_levels.py`). | Yes: kit22/23 boot with the level disarmed; measured 724 -> 1451 MHz. | ready |
| 4d | `drivers/soc/tegra/fuse/speedo-tegra114.c` | `tegra114_init_speedo_data()` computes the CPU/SoC speedo values but never stores them in `tegra_sku_info` (Tegra124/210 do). The Tegra114 DFLL CVB tables are evaluated with speedo 0, the c0 terms overflow `mv * 1000` in `round_cvb_voltage()`, and every OPP is clamped to 1000 mV, so the DFLL can't exceed what 1.0 V allows (1.45 GHz instead of 1.9125 GHz). | Store `cpu_speedo_value`/`soc_speedo_value` (`patches/speedo114.py`). Also worth a separate overflow guard in `round_cvb_voltage()`. | **Doesn't help yet:** fuse `0x12c` reads 3,817,664 (0x3A40C0), not a plain speedo, so the value still overflows. Needs the downstream Tegra 11 speedo decoding before it can be stored. | investigating |
| 5 | `drivers/i2c/i2c-core-base.c` | The I2C core rejects 7-bit address 0x00 even for DT-described clients. The Surface RT/2 Type Cover answers there. | Allow 0x00 when the client comes from firmware/DT. Likely contentious (general-call address); may need a quirk flag. | Yes. | todo |
| 6 | `arch/arm/boot/dts/nvidia/tegra114.dtsi` | The DFLL node lacks the required `nvidia,sample-rate`, so clk-dfll fails with -EINVAL on every Tegra114 board and there's no CPU DVFS. | Add `nvidia,sample-rate = <12500>;` (Tegra124 value). | Yes: cpufreq-dt comes up, 17 OPPs, up to 1.9125 GHz. | ready |

## Surface RT/2 platform support (new code, needs a proper series)

| # | Area | What | Status |
|---|------|------|--------|
| 7 | `arch/arm/boot/dts/nvidia/tegra114-microsoft-surface-2*.dts` | Board DT (base + DFLL variant). | todo, after the above lands |
| 8 | `arch/arm/mach-tegra` | Skip the secure-only EVP/SB_CTRL writes when running non-secure under TrustZone. Needs a clean detection method, not a hard-coded board check. | todo |
| 9 | `platsmp-surface.c` | Secondary CPUs via the ACPI parking protocol on arm32. | todo (design discussion first) |
| 10 | `i2c-hotplug-gpio.c` | Type Cover hotplug I2C mux driver (from Open-RT). | todo, check whether someone already posted it |
| 11 | `clk-tegra114.c` display | Don't re-parent DISP1/DISP2/DSI when the firmware framebuffer is live. | local-only for now (better: simpledrm/handover) |
| 12 | EFI stub `dtb=` | Always honour `dtb=` even when Secure Boot state is unknown. | local-only (jailbreak-specific) |

## Before sending

- Use `scripts/get_maintainer.pl` for the To/Cc lists, and find each bug's origin commit for the `Fixes:` tag.
- Run `scripts/checkpatch.pl --strict` on each patch.
- Send from the open-source email: one patch per bug, generic bugs first (1 to 4).
