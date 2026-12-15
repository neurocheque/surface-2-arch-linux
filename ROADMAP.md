# Roadmap

## Done (Dec 2026)
- **Mainline Linux 7.4** on the Surface 2 ([`kernel/`](kernel/README.md)): boots from eMMC with 4 CPUs (ACPI parking protocol), Wi-Fi, touch, Type Cover, sensors, sound, reboot and shutdown.
- **CPU DVFS:** Tegra114 DFLL + `cpufreq-dt`, up to 1.9125 GHz (from a fixed 1224 MHz on 5.17).
- **Safe kernel testing:** a one-time TEST boot entry (`kswitch try`), the USB `fix` command, and `go` asks for `ERASE` first.
- **Snappy UI tuning** in `tablet-tune` (CPU floor, PNG icons, no animations, Firefox policies).

## Next
Ordered by payoff for effort. Items marked **[U]** come from [UniSphere Systems' Surface 2 research](https://unisphere.systems/en/articles/linux-on-surface-2) (thanks to @neurocheque for the pointer, [#1](https://github.com/sidchintamaneni/surface-2-arch-linux/issues/1)). Their work is on Open-RT's 5.17 kernel; everything here is re-implemented on mainline from their write-ups.

| # | Item | Gain | Effort | Status |
|---|---|---|---|---|
| 1 | **[U] CPU clock skipper:** clear `SUPER_CCLKG_DIVIDER` (UEFI can leave a 3/4 skipper on) | up to +33% CPU | tiny | in kit20 (`patches/unisphere_fixes.py`), check with `surface-diag` |
| 2 | **[U] Wi-Fi power save off** (firmware can hang) | stability | tiny | in `tablet-tune` |
| 3 | **Thermal check at 1.9 GHz:** does `soctherm` probe and throttle? | safety | small | `surface-diag` runs a 60 s load test |
| 4 | **[U] EMC 408 → 792 MHz:** timings are in ACPI `\_SB.PEPD.DVF6` (SSDT-6, `tegra11_emc_table` rev 0x42); mainline has `tegra114-emc.c`, so convert the table to DT `emc-timings` | ~+40% memory bandwidth | medium | `surface-diag` dumps the ACPI tables |
| 5 | **Upstream series** in [`kernel/UPSTREAM.md`](kernel/UPSTREAM.md) | fewer local patches | small | 0003 (wm8962) in test |
| 6 | **Bridge robustness:** Mac IP changes break it | dev workflow | small | todo |
| 7 | **Type Cover missed at boot:** re-check detect after probe | reliability | small | todo |
| 8 | **`tegra-drm`:** panel black after any modeset | real display driver | medium | kit18 keep-on, untested |
| 9 | **2D acceleration:** `xf86-video-opentegra` (EXA/Render/Xv) | smoother UI, video scaling | medium | needs 8 |
| 10 | **[U] Bluetooth:** UART-D `ttyTHS1` 3 Mbaud RTS/CTS + Windows RT FP62_WIN7 firmware; two `mwifiex` fixes for that firmware | Bluetooth | medium | kernel/DT in kit20, `surface-bt` (needs firmware we can't ship) |
| 11 | **[U] H.264 decode:** mainline `tegra-vde` (T114 supported) or UniSphere's AVP route | smooth video | medium-large | todo |
| 12 | **USB host** on mainline | USB devices | small to test | todo |
| 13 | **Battery:** `tps65090` charger, find the fuel gauge | battery % | medium | todo |
| 14 | **[U] GPU clock 300 → 492 MHz** | faster GR3D | small, after 15 | todo |
| 15 | **[U] OpenGL ES 2 via Grate:** texture pitch and 4096-index fixes | GPU acceleration | large | todo |
| 16 | **Deeper CPU idle** (`cpuidle.off=1` today) | battery life | medium | todo |
| 17 | **[U] Cameras:** new Tegra114 VI driver (CSI-B uses CIL-C lanes, left powered down by UEFI) | cameras | very large | todo |
| 18 | HDMI, sleep, USB 3.0 | | unknown | not working for UniSphere either |

## Upstream-ish base: libre-tegra (codeberg.org/libre-tegra)
- `linux` (branch `stable`): Linux 7.3.1 + experimental Tegra patches, including the grate host1x/GR3D work the Mesa driver needs.
- `mesa` (branch `grate-wip`): Gallium driver "grate", with **"grate: support Tegra114"** (Sep 2026). The only known route to OpenGL on the Surface 2. Experimental.
- `fusee-tools` / `fusee-launcher-new` / `tegrarcm`: RCM (USB recovery) tooling for T114. Check whether the Surface 2 can enter RCM; that would make kernel testing unbrickable.

## Battery
- A `tps65090-charger` DT node → AC online and charging status.
- Find the fuel gauge. It isn't on any Tegra I²C bus as SBS or bq27xxx; check behind the HID sensor hub.

## Not possible
- **DRM video** (Netflix, Disney+, Prime Video): Widevine has no 32-bit ARM Linux build anymore.
