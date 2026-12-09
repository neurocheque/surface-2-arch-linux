# Roadmap

## Done (Dec 2026)
- **Mainline Linux 7.4** on the Surface 2 ([`kernel/`](kernel/README.md)): boots from eMMC with 4 CPUs (ACPI parking protocol), Wi-Fi, touch, Type Cover, sensors, sound, reboot and shutdown.
- **CPU DVFS:** Tegra114 DFLL + `cpufreq-dt`, up to 1.9125 GHz (from a fixed 1224 MHz on 5.17).
- **Safe kernel testing:** a one-time TEST boot entry (`kswitch try`), the USB `fix` command, and `go` asks for `ERASE` first.
- **Snappy UI tuning** in `tablet-tune` (CPU floor, PNG icons, no animations, Firefox policies).

## Next
1. **`tegra-drm` display:** the LTL106HL02 DSI panel lights up at boot, but goes black after any later modeset (rotation, DPMS). The DSI/DC registers are identical before and after, so the panel doesn't come back from sleep. Test kit18's "keep the panel on" change (`kernel/patches/apply.sh`), then fix it properly (panel reset polarity and timing, MIPI calibration `-110`).
2. **2D acceleration:** `xf86-video-opentegra` (EXA on GR2D, Render on GR3D, Xv overlays) on the `boot-drm` kernel with `DRM_TEGRA_STAGING`. It needs item 1 first.
3. **Upstream** the generic fixes in [`kernel/UPSTREAM.md`](kernel/UPSTREAM.md): wm8962 SYSCLK, Tegra114 PLL_A table, `pll_p_out1` init, arm32 EFI power-off, `tegra114.dtsi` DFLL `sample-rate`.
4. **Type Cover at boot:** `i2c-hotplug-gpio` sometimes misses a cover that's already attached. Re-check the detect line after probe.
5. **USB host** on mainline: untested. Plug in a stick and check `lsusb`.
6. **Landlock:** it's on in the mainline kernel (`CONFIG_SECURITY_LANDLOCK=y`). Once mainline is what the installer ships, `setup-desktop` can drop pacman's `DisableSandbox`. It's still needed on 5.17.
7. **Deeper CPU idle:** `cpuidle.off=1` because Tegra's power-gated idle states need secure-only registers. Try plain WFI-based states for battery life.

## Upstream-ish base: libre-tegra (codeberg.org/libre-tegra)
- `linux` (branch `stable`): Linux 7.3.1 + experimental Tegra patches, including the grate host1x/GR3D work the Mesa driver needs.
- `mesa` (branch `grate-wip`): Gallium driver "grate", with **"grate: support Tegra114"** (Sep 2026). The only known route to OpenGL on the Surface 2. Experimental.
- `fusee-tools` / `fusee-launcher-new` / `tegrarcm`: RCM (USB recovery) tooling for T114. Check whether the Surface 2 can enter RCM; that would make kernel testing unbrickable.

## Battery
- A `tps65090-charger` DT node → AC online and charging status.
- Find the fuel gauge. It isn't on any Tegra I²C bus as SBS or bq27xxx; check behind the HID sensor hub.

## Not possible
- **DRM video** (Netflix, Disney+, Prime Video): Widevine has no 32-bit ARM Linux build anymore.
