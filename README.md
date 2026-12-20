# Arch Linux ARM on the Microsoft Surface 2

Boot **Arch Linux ARM** on a Microsoft **Surface 2** (Tegra 4, 2013) from its internal storage, with Wi-Fi, the Type Cover, the touchscreen, and an optional XFCE desktop.

This repo has **no prebuilt binaries**. `build.sh` downloads the [Open Surface RT](https://open-rt.gitbook.io/open-surfacert/) project's public Surface 2 files and assembles a USB installer from them. Everything that makes this possible is their work; this repo only glues the pieces together for Arch.

> ⚠️ This permanently erases Windows RT from the tablet. Back up anything you care about first.

---

## Status

There are two kernels:

- **Open-RT's Linux 5.17**: what the USB installer puts on the tablet. It's proven and it's the fallback.
- **Mainline Linux 7.4** (experimental, [`kernel/`](kernel/README.md)): built from this repo and installed next to 5.17. It's faster (CPU scaling up to 1.9 GHz), and sound and shutdown work. Booting it through the one-time **TEST** boot entry means a bad kernel only costs a forced power-off.

| Works | 5.17 (installer) | Mainline 7.4 | Notes |
|---|---|---|---|
| Boot from internal storage (eMMC) | ✅ | ✅ | via the Surface 2 boot chain (see [How it boots](#how-it-boots)) |
| Display, 1920×1080 | ✅ `tegradrmfb` | ✅ `simpledrm` on the firmware framebuffer | A real `tegra-drm` + DSI panel kernel exists but is still experimental ([details](kernel/README.md#test-log)) |
| Touchscreen | ✅ | ✅ | Atmel `03EB:843C`, HID over I²C |
| Type Cover (keyboard + trackpad) | ✅ | ✅ | `045E:07DA`, HID over I²C on `i2c-5`. It's hot-plugged, and now and then it's missed at boot: detach it and snap it back on |
| Wi-Fi | ✅ | ✅ | Marvell 88W8797, `mwifiex_sdio` |
| All 4 CPU cores | ✅ | ✅ | mainline: ACPI parking protocol (`kernel/patches/platsmp-surface.c`) |
| CPU frequency scaling | ❌ fixed 1224 MHz | ✅ up to 1.9125 GHz | Tegra114 DFLL + `cpufreq-dt` (the `boot-fast` kernel) |
| Speakers / headphones | ✅ | ✅ | WM8962. Mainline needed three fixes (see [`kernel/UPSTREAM.md`](kernel/UPSTREAM.md)) |
| Reboot / shut down | ✅ | ✅ | mainline needed EFI power-off on arm32 |
| Rotation, accelerometer | ✅ | ✅ | `auto-rotate` (see [tablet tuning](#step-8--tablet-tuning-recommended)) |
| Battery percentage | ❌ | ✅ | SBS gauge at I²C 0x0b; the bus must run at 100 kHz ([UniSphere](kernel/UNISPHERE-PORT.md)) |
| Microphones | ❌ | ✅ | WM8962 digital mics (GPIO2/GPIO5); set the `Input Mode` mixer to `Digital` |
| H.264 hardware decoding | ❌ | ✅ Baseline/Main (CAVLC) up to 1080p | mainline `tegra-vde`, GStreamer `v4l2slh264dec`, bit-exact. High profile/CABAC needs NVIDIA's AVP firmware |
| Cameras (rear OV5693, front AR0330) | ❌ | ✅ raw frames | Tegra114 support in staging `tegra-video`. No ISP: frames are raw Bayer in the VI's 7+7-bit layout (`tools/raw2png.py`). Rear full resolution doesn't stream yet |
| GPU (3D, GLES 2.0) | ❌ | ✅ headless | UniSphere's Grate/Mesa in `/opt/grate` on the render-only `tegra-drm`; not yet used by the desktop (needs the real display driver) |

| Doesn't work | Why |
|---|---|
| **USB port under Linux** (keyboards, sticks, everything) | The 5.17 kernel brings up the USB host but never sees a device (`tegra-phy … suspend ok`). Mainline describes the port as a host with VBUS on, but that's **untested**. The UEFI firmware *can* read USB, which is why a USB stick works for installing. |
| Bluetooth | Needs the `FP62_WIN7` firmware from a **first-generation Surface RT** recovery image (the Surface 2's own firmware doesn't work with `mwifiex`). UART and scripts are ready ([UniSphere port](kernel/UNISPHERE-PORT.md)) |
| Memory clock 792 MHz | Runs at 408 MHz. The board's own timing table is dumped, but a wrong table corrupts memory, so the conversion is being done carefully |
| Netflix, Disney+, Prime Video (DRM video) | Widevine has no 32-bit ARM Linux build anymore. That's a licensing wall, not a driver one. |
| Booting from microSD | The firmware can't boot from it. (Linux can use it as storage.) |

---

## Is it a Surface 2 or a Surface RT?

Both say "Surface" and "Windows RT" under the kickstand, so it's easy to mix them up. **They need different kernels**, and a Surface RT kernel on a Surface 2 (or the other way round) hangs silently at the Surface logo.

| | Surface RT (2012) | **Surface 2 (2013)** |
|---|---|---|
| Back / kickstand | dark grey (titanium) | **silver** |
| Kickstand angles | 1 | **2** |
| SoC | Tegra 3 | **Tegra 4** |
| Model number | 1516 | **1572** |

This repo is **Surface 2 only**. For the Surface RT, use [Nura (postmarketOS)](https://wiki.postmarketos.org/wiki/Microsoft_Surface_RT_(microsoft-surface-rt)) or Open-RT's Raspberry Pi OS image.

---

## What you need

- A Surface 2, charged to at least 50%
- A USB stick, 4 GB or larger (it gets erased)
- A **USB hub and a USB keyboard** for the jailbreak and installer steps. The Type Cover doesn't work in those menus. Afterwards, in Linux, only the Type Cover works.
- A Linux machine to run `build.sh` (or a Linux VM). It needs about 30 GB free space.
- [balenaEtcher](https://etcher.balena.io/) or `dd`

---

## Step 1 – Disable Secure Boot (jailbreak)

The Surface 2 only boots Microsoft-signed code until you jailbreak it. Use the **[Tegra Jailbreak USB](https://windows-rt-devices.gitbook.io/windows/tools/tegra-jailbreak-usb)** (Golden Keys + Yahallo).

1. Format a USB stick as **FAT32 with an MBR partition table**, and extract `Tegra_Jailbreak_USB.zip` to it.
2. Plug the stick and a keyboard into a hub, and the hub into the Surface.
3. **Boot from USB:** with the tablet off, hold **Volume Down**, tap **Power**, and let go of Volume Down when the Surface logo appears. Don't hold Power down; that forces a shutdown.
4. Choose **Install Golden Keys**, then **Accept and Install**. The tablet reboots.
5. Boot from USB again and choose **Install Yahallo**. It should say `SecureBoot = 0x0`. Then hold Power to turn it off.

### If Yahallo fails with `0xc0000428` (signature error)

Your Windows RT 8.1 has the post-October-2016 "jailbreak-killing" updates. The fix is to **wipe the internal storage** and run both steps again:

1. In Windows, **Shift + Restart** → Troubleshoot → Advanced options → Command Prompt. If it asks for a BitLocker key, choose **Skip this drive**.
2. **Unplug all USB drives and SD cards first**, so the only disk listed is the internal one (about 29 GB).
3. Run `diskpart`, then `list disk`, `select disk 0`, `clean`, `exit`.
4. The tablet will now boot-loop when you power it on normally. That's expected. Boot from the jailbreak USB with Volume Down, run **Install Golden Keys**, then **Install Yahallo**.

---

## Step 2 – Build the installer

On a Linux machine:

```bash
sudo apt install xz-utils unzip curl fdisk e2fsprogs mtools ntfs-3g binutils python3   # Debian/Ubuntu
git clone <this repo> && cd surface2-arch
./build.sh
```

`build.sh`:
1. Downloads three files from `files.open-rt.party/Linux/Distro/` (about 4 GB in total) into `downloads/`.
2. Takes the **Arch Linux ARM** root filesystem from `archlinux-surface2.img.xz`.
3. Takes the **Surface 2 boot chain and Linux 5.17 kernel** from `surface-2-rpi-bookworm-bootfiles.zip`.
4. Takes **WinPE** and the matching **kernel modules, Wi-Fi firmware, `wpa_supplicant` and `i2c-tools`** from Open-RT's Raspberry Pi OS installer. The modules have to match the kernel exactly: `5.17.0-rc4-next-20220217-g21d89a4d51a7`.
5. Adds the files in `overlay/` to the Arch root filesystem.
6. Writes `out/arch-emmc.img` (the full internal-storage image) and `out/surface2-arch-installer.img.xz` (the USB stick image).

## Step 3 – Flash the USB stick

Use balenaEtcher with `out/surface2-arch-installer.img.xz`, or:

```bash
xz -dc out/surface2-arch-installer.img.xz | sudo dd of=/dev/sdX bs=4M status=progress conv=fsync
```

> **macOS:** `dd` to `/dev/rdiskN` fails with `Operation not permitted` unless Terminal has Full Disk Access. Etcher avoids that problem.

## Step 4 – Install to the internal storage

1. Plug the installer stick and a USB keyboard (through a hub) into the Surface.
2. Boot from USB (Volume Down + Power). **WinPE takes 1–3 minutes to load**; it's reading about 240 MB through the firmware's slow USB driver.
3. A command window shows *"To install Arch Linux on this Surface 2, type: go"*. Type `go` and press Enter, then press any key at the warning.
4. Wait for **DONE**. Writing about 2.2 GB takes a few minutes.
5. **Unplug the USB stick**, then type `exit`. WinPE restarts the tablet.
6. Let it boot normally, without Volume Down. You'll see four Tux penguins (one per CPU core), then a login prompt.

## Step 5 – First boot

Log in with **`alarm` / `alarm`**. The root password is **`root`**. Change both:

```bash
passwd
su -c passwd
```

> `su` asks for **root's** password (`root`), not yours. There's no `sudo` until `setup-desktop` installs it. You can also log in as `root` on another console with **Ctrl+Alt+Fn+F2**.
>
> `sshd` is enabled out of the box: once Wi-Fi is up, `ssh alarm@<ip>` from another machine (root login over SSH is disabled; use `su`). That's much nicer than typing on the Type Cover.

If the Type Cover doesn't respond right away, detach it and snap it back on. It's hot-plugged and appears as `hid-over-i2c 045E:07DA Keyboard` in `dmesg`.

On first boot, `grow-root.service` expands the root partition to fill the internal storage. It writes a log to `/var/log/grow-root.log`.

## Step 6 – Wi-Fi

```bash
su -c "wifi-connect 'Your Network' 'your-password'"
```

This loads `mwifiex_sdio`, writes `/etc/wpa_supplicant/wpa_supplicant-mlan0.conf`, starts the bundled `wpa_supplicant`, and gets an address over DHCP through `systemd-networkd`. The saved network reconnects at every boot through `wifi-start.service`.

## Step 7 – Desktop (optional)

```bash
su -c setup-desktop
reboot
```

This installs XFCE, LightDM, NetworkManager with its Wi-Fi applet, sudo, Xorg with libinput (touch and trackpad), and then, where available for armv7h, the Onboard on-screen keyboard (it starts at login and pops up when you tap a text field; Squeekboard is Wayland-only and won't work under XFCE/X11), a PDF reader, an ebook reader, mpv and a browser. Expect 30–60 minutes over Wi-Fi. It also replaces the bundled `wpa_supplicant` with Arch's own packages and turns off Wi-Fi power saving.

> `setup-desktop` waits for the clock to sync over NTP first. On a freshly installed system the clock may still be wrong until NTP has synced once (the Palmas RTC keeps it afterwards), and pacman's signature checks fail with a wrong clock.

## Step 8 – Tablet tuning (recommended)

```bash
su -c "tablet-tune $USER"
```

Everything in it was tested on a real Surface 2:

| What | Why |
|---|---|
| 1 GB swap file, `swappiness=60` | Only 2 GB RAM and no zram in this kernel; without swap, Firefox freezes the whole desktop |
| xfwm4 compositor **off** | No GPU acceleration, so every shadow and fade is drawn by the CPU. Turning it off makes dragging and scrolling noticeably snappier |
| Adwaita-dark everywhere | Dark mode (GTK, Firefox, the LightDM login screen, Onboard) |
| Firefox `user.js` + `policies.json` | Few content processes, no smooth scrolling or animations, unloads tabs when memory is low, **uBlock Origin** preinstalled (less JavaScript to run, and every pixel is drawn by the CPU) |
| Snappy UI | CPU floor raised to ~1 GHz on mainline (`cpu-snappy.service`, so a tap doesn't start from 306 MHz), the PNG icon theme `AdwaitaLegacy` (the SVG one starts a sandboxed `glycin` renderer for each icon), no GTK animations, no Notes/Clipman autostart. **Not** xfwm4 outline moves: their server grab got stuck with touch input |
| Speakers unmuted, PipeWire + `pavucontrol` | WM8962 codec works; the ALSA mixer starts with the speaker path off |
| mpv: `hwdec=no`, YouTube at 720p **H.264** | This preset uses software decoding on both kernels. 720p H.264 plays, 1080p doesn't. Avoid YouTube in Firefox (VP9/AV1). Mainline also has a separate [GStreamer hardware decode path](kernel/README.md#testing-h264-decoding). |
| Auto-rotate (`auto-rotate`) | Reads the HID accelerometer directly. It uses the **Windows** axis convention (upright: y=−1 g, face up: z=−1 g), so `iio-sensor-proxy` reports "face-down"/"undefined" and is masked. Locked to landscape while the Type Cover is attached |
| Power button → **Ask** | Only `s2idle` exists and `cpuidle.off=1`, so suspend saves almost nothing and resume is untested |
| **Onboard** keyboard, docked at the bottom, keyboard button in the top panel, also on the lock and login screens | See below |

### On-screen keyboard gotchas (Onboard on XFCE)

- **Keys light up but nothing gets typed** happens because a floating Onboard window makes xfwm4 move keyboard focus to its internal no-focus window. A **docked** Onboard (`org.onboard.window docking-enabled true`, `force-to-top true`) is a `_NET_WM_WINDOW_TYPE_DOCK` window, and the focus stays in your app.
- Set `touch-input` to `none` and `key-synth` to `XTest`, so taps act as plain clicks (the Atmel touchscreen's XInput multitouch events are unreliable).
- Squeekboard is Wayland-only, so it does nothing under XFCE/X11.

## Performance: what's possible, what isn't

- **CPU:** on 5.17 the CPU runs at a **fixed 1224 MHz** (12 MHz crystal × PLLX N=102, measured through `/dev/mem`). The **mainline `boot-fast` kernel** scales it with the Tegra114 DFLL: 17 steps up to **1.9125 GHz** (`cpufreq-dt`, `schedutil`). That needed a `vdd-cpu` rail plus a DFLL node in the Surface 2 DT, and one property mainline's `tegra114.dtsi` is missing (`nvidia,sample-rate`).
- **Where the lag comes from now:** drawing. Without a GPU driver, the CPU draws every pixel of the 1920×1080 screen: Firefox, scrolling, window moves and video scaling.
- **GPU:** Mesa has no driver for Tegra 4's GR3D. The libre-tegra project has an experimental `grate` Gallium branch with Tegra114 support (see [ROADMAP](ROADMAP.md)). Even then, GTK3/XFCE would still draw with cairo on the CPU.
- **2D acceleration (in progress):** mainline supports the Tegra114 GR2D/GR3D engines through host1x. `xf86-video-opentegra` supports Tegra114 and uses them for EXA (copies and fills), Render and Xv overlays. It needs the `tegra-drm` display kernel, which still loses the panel after a modeset.
- **Video:** use mpv at 720p H.264 for software playback. On mainline, test progressive Baseline/Main CAVLC with [the VDE check](kernel/README.md#testing-h264-decoding). Main profile alone doesn't tell you whether the stream uses CABAC, which this driver rejects. DRM-protected services can't work (no 32-bit Widevine).
- **Sensors (for whoever adds auto-rotate, ambient light etc.):** a HID sensor hub on `i2c-0 0x28` (`045E:07BD`) exposes `accel_3d`, `gyro_3d`, `dev_rotation` and `als` via IIO. There's also `nct1008` (temperature, `2-004c`), `tps65090` (charger, `4-0048`) and `palmas` (PMIC/RTC, `4-0058`).

---

## How it boots

```
UEFI firmware (Secure Boot disabled by Yahallo)
  └─ \EFI\Boot\bootarm.efi          Microsoft Windows Boot Manager (signed)
      └─ \EFI\Microsoft\Boot\bcd     modified BCD from Open-RT ("lol hax")
          └─ \test.efi               Open-RT loader
              └─ \boot.efi           Linux 5.17 EFI-stub kernel (Open-RT, patched)
                    reads \cmdline.txt:
                    dtb=tegra114-microsoft-surface-2.dtb root=/dev/mmcblk0p2 rootwait rw console=tty1 cpuidle.off=1
```

That's the chain the installer sets up. Installing the mainline kernel (`kernel/`) adds to it:

```
\EFI\Microsoft\Boot\bcd   default "Arch Linux"   → \test.efi     → \boot.efi   (the promoted kernel)
                          one-time "TEST kernel" → \test-try.efi → \btry.efi   (kswitch try …)
\boot-5.17.efi                                   Open-RT's kernel, kept as the fallback
\boot-safe.efi  \boot-fast.efi  \boot-drm.efi    mainline builds; each carries its own dtb= in its built-in cmdline
```

`kswitch try safe|fast|FILE` boots a kernel once, `kswitch promote …` makes it the default, and `kswitch default-old` goes back to 5.17. If even the boot menu breaks, type `fix` on the USB installer stick.

Internal storage layout (`arch-emmc.img`, GPT):

| # | Type | Size | Contents |
|---|---|---|---|
| 1 | EFI System (FAT32) | 256 MB | boot chain above; `bootarm.efi` is also copied to `\EFI\Microsoft\Boot\bootmgfw.efi` |
| 2 | Linux | grows to fill the disk | Arch Linux ARM + `overlay/` + bundled bits in `/opt/wpa` |

The installer stick is GPT with a single FAT32 partition holding Open-RT's WinPE, plus `arch-emmc.img`. `go.bat` runs `diskpart` (`sel dis 0`, `clean`) and then `wdd if=arch-emmc.img of=\\.\PHYSICALDRIVE0`.

---

## Lessons learned (things that **don't** work, so you don't try them again)

- **Starting `boot.efi` directly from a UEFI shell hangs** on the Surface 2. The UEFI shell runs fine (so Secure Boot really is off), but the kernel only boots when started through `bootmgr → bcd → test.efi`.
- **The root filesystem can't live on USB.** Linux can't see USB on this kernel. The kernel stops at `Waiting for root device /dev/sda2...`.
- **There's no initramfs trick either.** This `boot.efi` stub has the `initrd=` command-line loader compiled out, and `test.efi` doesn't provide `LINUX_EFI_INITRD_MEDIA_GUID`. That's why the install goes through WinPE, whose USB drivers work.
- **Surface RT kernels and images** (Nura/postmarketOS, Open-RT's Surface RT kernel) **hang silently** on a Surface 2. Check the model first.
- **Nura (postmarketOS) lists the Surface 2 as "not booting".**
- **Open-RT's `archlinux-surface2.img.xz` on its own** uses an old 3.4 kernel with U-Boot from microSD. We only use its root filesystem.
- **Firmware and FAT:** the Surface firmware is picky. Open-RT notes that FAT32 created on Linux with the "proper" type sometimes isn't recognized, and `W95 FAT32 (LBA)` is safest on MBR sticks. The GPT sticks produced here boot fine.
- **pacman 7's download sandbox needs Landlock**, which the 5.17 kernel doesn't have (`restricting filesystem access failed because Landlock is not supported by the kernel` → `failed to retrieve some files`). `setup-desktop` adds `DisableSandbox` to `/etc/pacman.conf`. It also adds `IgnorePkg = linux-armv7`, because Arch's own kernel is never booted here. (The mainline kernel in `kernel/` has Landlock, so the sandbox could come back once that's the default.)
- **macOS:** it never auto-mounts EFI System Partitions (`diskutil mount diskNs1`). Raw `dd` needs Full Disk Access.

## Battery

✅ Works on the mainline kernel (kit26+): a Smart Battery (SBS) gauge at I²C `0x0b` on `i2c@7000c500`, battery-detect on GPIO PJ5, standard `sbs-battery` driver, shown by upower and the panel indicator (`sbs-2-000b`: charge, status, voltage, current, cycle count, design vs. full capacity).

Two catches, found with the help of [UniSphere Systems' research](kernel/UNISPHERE-PORT.md):
- **The gauge only answers at 100 kHz** (it's an SMBus device). The bus ran at 400 kHz, so it NAKed every read, which is why earlier `i2cdetect` scans didn't find anything at `0x0b`.
- Its serial number comes back with a bad PEC checksum; `patches/sbs_serial_pec.py` treats that one field as unavailable instead of failing.

Not done yet: a `tps65090-charger` node for the "AC online" status (the battery's own charging/discharging status already works).

---

## Credits

- **UniSphere Systems** ([Linux on Surface 2](https://unisphere.systems/en/articles/linux-on-surface-2)): the CPU clock-skipper quirk, where the EMC timing table lives in ACPI, Bluetooth on UART-D and the FP62 firmware `mwifiex` fixes. Re-implemented here from their write-ups (pointer from @neurocheque, issue #1).

- **[Open Surface RT](https://open-rt.gitbook.io/open-surfacert/)**: Surface 2 kernel, boot chain, WinPE installer, Raspberry Pi OS and Arch images. This repo wouldn't exist without them.
- **Yahallo**: @imbushuo, @Jeybee, @Leander. **Golden Keys**: @never_released & TheWack0lian. **Tegra Jailbreak USB**: @jwa4, @lgibson02.
- **[Arch Linux ARM](https://archlinuxarm.org/)**.

## License

The scripts and docs in this repo are MIT licensed (see `LICENSE`). The files `build.sh` downloads (Windows PE, Microsoft Boot Manager, the Linux kernel, Debian and Arch binaries) are covered by their own licenses and **must not be committed to this repo**.
