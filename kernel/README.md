# Mainline kernel for the Surface 2 (experimental)

Linux **7.4-rc5**, plus a Surface 2 device tree ported from Open-RT's 5.17 DTB, plus the local patches in `patches/apply.sh`.

**Status (2026-12-09):** in daily use on the author's tablet as the default kernel (`boot-fast.efi`).
- **Working:** eMMC, Wi-Fi, Type Cover, touch, sensors and auto-rotate, sound (speakers and headphones), reboot and shutdown, and **all 4 CPUs with DVFS up to 1.9125 GHz**. The display uses `simpledrm` on the UEFI framebuffer, with X on `modesetting`.
- **Experimental:** `boot-drm.efi`, the real `tegra-drm` display driver with the DSI panel. It works at boot, but the panel goes black after any later modeset.
- **Also working (kit26+):** battery status, digital microphones, H.264 hardware decoding (`tegra-vde`), both cameras (raw frames), and headless GLES2 on the GPU (Grate/Mesa).
- **Not yet:** USB host (untested), the GPU driving the desktop (needs `tegra-drm`, which currently kills touch), Bluetooth (firmware), EMC 792 MHz, and deeper CPU idle states.

Generic mainline bugs found on the way, and their upstream status: [`UPSTREAM.md`](UPSTREAM.md).

## What's in here
| File | What |
|---|---|
| `dts/tegra114-microsoft-surface-2.dts` | Board DT: PMICs, I²C devices (touch, sensor hub, codec, temp), eMMC/SD/SDIO Wi-Fi, USB host, keys, Hall sensor, sound, Type Cover |
| `dts/tegra114-microsoft-surface-2-dfll.dts` | Base + DFLL CPU DVFS (`vdd_cpu` = Palmas SMPS123 on PWR_I2C, plus the `nvidia,sample-rate` that `tegra114.dtsi` is missing) |
| `dts/tegra114-microsoft-surface-2-drm.dts` | DFLL + `tegra-drm`: DC0 → DSI-A (4 lanes) → Samsung LTL106HL02 panel, PWM backlight |
| `patches/apply.sh` | All source patches, each with a comment explaining why: TrustZone-safe early init, display clocks, EFI stub `dtb=`, the Type Cover's I²C address 0x00, SMP via the parking protocol, sound (PLL_A table, `pll_p_out1`, wm8962 SYSCLK), arm32 EFI power-off, panel keep-on (experimental) |
| `patches/platsmp-surface.c` | Secondary CPUs via the ACPI parking protocol (mailboxes at `0x82001000`) |
| `patches/i2c-hotplug-gpio.c` | Type Cover hotplug I²C driver (posted upstream Oct 2025, not merged) |
| `surface2.config` | Fragment on top of `tegra_defconfig` |
| `make-kit.sh` | Builds `boot-safe.efi`, `boot-fast.efi`, `boot-drm.efi`, the DTBs and `modules.tar` |
| `make-bootmenu.sh` | Builds the patched `test-try.efi` for the one-time TEST boot entry |
| `kswitch` | On the tablet: install a kit and pick which kernel boots |
| `bridge/` | Command bridge used to develop on the tablet remotely (see below) |
| `UPSTREAM.md` | Tracker for patches that should go upstream |

## How it boots without Open-RT's stub patch
`CONFIG_CMDLINE_FORCE` makes the EFI stub use the built-in command line, including
`dtb=` (see `drivers/firmware/efi/libstub/file.c`, the `do_builtin` path). So each
`.efi` carries its own DTB name:

| Image | DTB | What |
|---|---|---|
| `boot-safe.efi` | `s2-mainline.dtb` | No CPU scaling; the most conservative build |
| `boot-fast.efi` | `s2-mainline-dfll.dtb` | DFLL CPU DVFS. **Current default** |
| `boot-drm.efi` | `s2-mainline-drm.dtb` | DFLL + `tegra-drm` + panel driver + `DRM_TEGRA_STAGING` (experimental) |

The built-in command line is `quiet loglevel=4 panic=15 root=/dev/mmcblk0p2 rootwait rw console=tty1 cpuidle.off=1 clk_ignore_unused pd_ignore_unused regulator_ignore_unused`.

## Differences from the 5.17 kernel
- **Display:** `simpledrm` on the UEFI framebuffer by default (5.17 used `tegra-drm`). Mainline has the panel driver (`panel-samsung-ltl106hl02.c`); see the test log for why `boot-drm` isn't the default yet.
- **CPU:** 306 MHz to 1.9125 GHz with `boot-fast` (5.17: fixed 1224 MHz).
- **USB:** Open-RT described the port as a *device* (UDC, `dr_mode = "otg"`). Here it's an EHCI **host** with `usb2_vbus` (GPIO K1) on. Untested.
- **Landlock** is enabled, so pacman's download sandbox works (5.17 needed `DisableSandbox`).

## Testing kernels safely (boot menu + one-time boot)
The first mainline test showed a black screen, and recovering meant a full reinstall. Never again:
- `kswitch setup` (already done on new installs) adds a second boot-manager entry, **TEST kernel**,
  which loads `\btry.efi` via a patched copy of Open-RT's `test.efi` (`make-bootmenu.sh`).
- `kswitch try safe|fast|FILE` sets the boot manager's one-time **bootsequence** to the TEST entry. The boot
  manager clears it as it boots, so a hanging test kernel only costs a forced power-off: the next
  boot is the default (working) kernel again. No USB stick, no keyboard.
- Last resort, if even the boot menu breaks: boot the USB stick and type `fix` (restores
  `boot-5.17.efi` and the original BCD, keeps all files). `go` asks for `ERASE` first.

## Test plan
1. `kswitch install <kit>` → `kswitch try safe` → reboot. Check touch, Wi-Fi (`wifi-connect`), Type Cover (attach/detach), sound, and `lsusb` with a stick plugged in.
2. `kswitch try fast` → reboot. Check `scaling_cur_freq` and `scaling_available_frequencies` under `/sys/devices/system/cpu/cpu0/cpufreq/`, then run something heavy and watch for crashes.
3. Only when a kernel works: `kswitch promote safe|fast|FILE`. Back to Open-RT's kernel: `kswitch default-old`.

## Testing H.264 decoding

Boot a mainline kernel (`boot-fast` is enough, no need to switch to
`boot-drm`). From the repo root, run [`tools/test-tegra-vde.sh`](../tools/test-tegra-vde.sh)
as the desktop user. It needs FFmpeg with libx264, GStreamer tools, the base,
good and bad plugins (including `y4menc`, `h264parse` and `v4l2codecs`), awk,
coreutils and diffutils. Check `gst-inspect-1.0 v4l2slh264dec` if detection fails.
Check access to the media and video devices and look for `tegra-vde` in
the kernel log. The installer kernel (5.17) lacks this path.

The test generates two progressive CAVLC clips of 24 frames each, 720p
Baseline and 1080p Main with B-frames. It requests `v4l2slh264dec` explicitly
and compares every decoded frame with FFmpeg in display order. A missing
decoder, timeout, short output or pixel mismatch fails the test. Check the
kernel log for new lock warnings when testing patch 0007, even on a pass.
Use `tools/test-tegra-vde.sh --software-check` with `openh264dec` to check
the comparison on a development host without VDE.

This isolates decoding from the network and display. For a separate visual
check with a compatible local file (video only), run

```sh
gst-launch-1.0 filesrc location=sample.mp4 ! qtdemux ! h264parse ! \
    v4l2slh264dec ! videoconvert ! autovideosink
```

Keep a software path for CABAC and field pictures. A pass here says nothing
about real-time playback, audio sync or which decoder a player selects.

## Command bridge (bridge/)
The tablet runs `surface-bridge.service` (`bridge/agent.sh`). It polls a host over SSH for `cmd.sh`, runs each new `# id=N` once, and uploads `out/N.out`. On the host, `bridge/gate.sh` is the forced command for the tablet's key, so the key can only `get`, `put` and fetch `file`s. Set it up with `bridge/bootstrap.sh user@host`. Commands that reboot must guard themselves with a `/root/.done-N` marker.

## If it doesn't boot
Hold power to force it off and turn it on again: a test kernel only boots once. If the **default** kernel is broken, boot the USB installer stick (Volume Down + Power) and type `fix`. Or, by hand in the WinPE prompt:
```
diskpart
  sel dis 0
  sel par 1
  assign letter=S
  exit
copy /y S:\boot-5.17.efi S:\boot.efi
exit
```
(unplug the stick before `exit`; WinPE restarts the tablet into the old kernel)

## Test log
All entries are from 2026-12-03 unless noted.

**Getting it to boot**
- `boot-safe.efi`: **black screen** after the Surface logo, no Wi-Fi. Recovered by reinstalling (before the boot menu and `fix` existed). **Cause:** `CONFIG_SYSFB_SIMPLEFB=y` turned the EFI framebuffer into a `simple-framebuffer` device, which `efifb` doesn't bind to, and neither `FB_SIMPLE` nor `SIMPLEDRM` was enabled. Fixed in `surface2.config`.
- Boot menu: the patched `test-try.efi` was refused by bootmgr with **0xc0000221**. `test.efi` is test-signed, and editing it breaks the signature (fixing the PE checksum alone wasn't enough). Fixed by dropping the signature plus `nointegritychecks` (`16000048`) on the TEST entry only. **Verified:** the one-time bootsequence is cleared even when the test kernel hangs.
- kit2–kit4 (`efifb` fix, `panic=15`, `rootdelay=15`, `regulator_ignore_unused`): still black, with no panic reboot, so it hangs before mounting root.
- The EFI stub **ignores `dtb=` unless it can confirm Secure Boot is off** (`drivers/firmware/efi/libstub/fdt.c`). With Yahallo that may read as unknown, and the kernel gets an empty DT. Patched (kit5). Still black, so there was a second problem.
- **Don't** read RAM at `0xf8000000` from the 5.17 kernel via `/dev/mem` (a ramoops reader): it blanked the 5.17 display until disabled.
- Reboot markers (`patches/debug/s2mark.c`): the stub prints `Exiting boot services...`, then it hangs before `early_initcall`.
- **Root cause #1, TrustZone:** under Windows' UEFI the kernel runs **non-secure**. `tegra_init_early()` writes the EVP CPU reset vector and `SB_CTRL` (secure-only) and faults before any console. Skipped on Surface machines.
- **Root cause #2, display clocks:** `clk-tegra114.c` `init_table` re-parents DISP1/DISP2 and DSIA/B-LP to PLL_P, so the firmware scanout tears, then goes black. Patched out.
- **Root cause #3, backlight:** probing `pwm-tegra` resets the PWM and the backlight goes off. PWM + `pwm-backlight` are disabled in the base DT (the firmware's brightness stays).
- **Root cause #4, PMC core domain:** mmc, usb, sound and the Wi-Fi power sequence all waited on `core-domain`, which needs `core-supply`. Added `vdd_core` = Palmas SMPS457 (1.10 V, never lowered).
- ✅ **7.4.0-rc5 boots to userspace.** With only `efifb`, logind doesn't mark seat0 graphical and LightDM never starts X, so switched to `SYSFB_SIMPLEFB` + `DRM_SIMPLEDRM`. ✅ LightDM + Xorg (`modesetting`, 1920x1080).
- ✅ **4 CPUs.** Open-RT's Surface `smp_ops` implement the ACPI *parking protocol* with mailboxes at `0x82001000 + n*4K`. Re-implemented as `platsmp-surface.c`. Log: `smp: Brought up 1 node, 4 CPUs`. Reboot works.

**Making it usable**
- **Sound** (kit12 to kit14), three separate bugs: (1) the Tegra114 PLL_A table had no 564.48 MHz entry; (2) `pll_p_out1` is left off by the Surface UEFI, so PLL_A had no valid input; (3) wm8962 `configure_bclk()` switched SYSCLK off behind DAPM, which gave a silent DAC and "DC servo timed out" (found by setting SYSCLK_ENA over I²C during playback). The speaker path also needs the SPKOUTL/R Mixer DAC switches on (saved with `alsactl store`).
- **Shutdown** hung at "reboot: Power down" with RCU stalls: arm32 never registered EFI power-off. Fixed (kit15).
- **CPU DVFS** (`boot-fast`): the DFLL failed with `-EINVAL` because `nvidia,sample-rate` is missing from `tegra114.dtsi`. With it added: `cpufreq-dt`, 17 OPPs, up to 1.9125 GHz. Promoted to default.
- **`tegra-drm` display** (`boot-drm`, kit16): the LTL106HL02 panel lights up at boot (1920x1080, X on `modesetting`). But every later modeset (xrandr rotate, output off/on, and so DPMS too) leaves it **black with the backlight on**, and logs `tegra-dsi: MIPI calibration failed: -110` (the boot enable logs it too, but works). A register dump before and after an off/on showed the **DSI and DC registers identical**, so the Tegra side comes back and the panel doesn't wake from display-off/sleep. kit17/kit18 keep the panel on across modesets (experimental, untested); kit18 also enables `DRM_TEGRA_STAGING` for `xf86-video-opentegra`. Default stays `boot-fast`.
- **Type Cover:** on 2 of 7 boots a cover attached at boot wasn't detected (the detect GPIO read low; hotplug IRQ never fired). Reattaching fixes it.

- 2026-12-15 **CPU really ran at half speed.** perf measured 724 MHz while cpufreq reported 1.91 GHz. Cause 1: the Surface UEFI leaves soctherm level 1 armed as a light CPU throttle at 30 C, and mainline keeps it, so the CCLK_G skipper held 50%. Disarming firmware levels in `soctherm_init()` (kit22) gave a measured **1451 MHz**. Cause 2: every DFLL OPP is 1.0 V because `speedo-tegra114.c` never stores the speedo value and the CVB math overflows, which caps the clock at about 1.45 GHz (open).
- 2026-12-15 **Restart without the power button:** arm32 restarts through EFI ResetSystem now (kit21+). Confirmed: kit22 restarted on its own. kit23 is the default.
- 2026-12-16 **kit26-30 (overnight UniSphere port):** battery (I²C3 at 100 kHz), digital mics, `tegra-vde` H.264 (+ mutex fix, upstream candidate 0007), render-only `tegra-drm` + Grate/Mesa GLES2 (host1x firewall off), both cameras streaming raw frames. **kit30 is the default** (`boot-kit23.efi` kept for rollback: `kswitch try /boot/efi/boot-kit23.efi`). A kernel-update guard (`kit-test-guard`) reboots a test kernel back to the default if it loses the bridge for 6 min.
- 2026-12-16 **`boot-drm` (kit30) + GPU, attended:** the panel lights up on `tegra-drm` and X runs on it, but **the touchscreen sends no interrupts at all** in this mode (the i2c-hid chip still answers its descriptor). Same symptom as the Dec 3 drm tests. Not the cause: re-binding `i2c_hid`, or driving the panel reset line PK6 high. Next: diff against Open-RT 5.17 (config + DT), where `tegra-drm` and touch worked together. Until then the GPU can't drive the desktop.
- 2026-12-15 Lesson: never read FUSE registers raw through `/dev/mem`. With the fuse clock gated it hangs the bus (the tablet froze). Read `/sys/bus/nvmem/devices/fuse/nvmem` instead.
- 2026-12-16 wm8962 SYSCLK fix sent upstream (v1); Sashiko flagged a DAPM race; v2 takes the DAPM mutex in `hw_params`.

**Lessons**
- Bridge: a `device_commit_files` upload of `cmd.sh` can land late or not at all. Write `cmd.sh` directly into the shared folder and check its `# id=` line before waiting for output.
