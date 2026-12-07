# Image Variants

This fork adds three prebuilt image flavours on top of the upstream builder. All share the same Debian 13/trixie `armhf` rootfs, mainline or legacy U-Boot, FEL boot path, Wi-Fi, Bluetooth, SSH, and the PocketCHIP power/lock helpers. They differ in the desktop session, the device-tree overlay and, for the server variant, the boot medium.

| | PocketCHIP | Desktop CHIP | Server CHIP |
| --- | --- | --- | --- |
| Display | PocketCHIP LCD (pocketchip-v73 overlay) | CHIP HDMI adapter (dip-hdmi overlay) | none, UART console |
| Session | LXDE (Openbox + lxpanel) with a touch-sized bottom panel | XFCE | no desktop, SSH and serial getty |
| Fallback | `i3` still installed | none | none |
| Rootfs | USB/FEL image | USB/FEL image | NAND SLC installer |
| Extras | PICO-8 0.2.4, SunVox 2.1.4d (lofi), pocketchip-batt binary | PICO-8/SunVox not installed | compilers, headers, debuggers |
| Keyboard | PocketCHIP matrix keymap and Fn layers | USB keyboard, default keymap | USB/serial keyboard, default keymap |

The image is a USB root filesystem: write it to a USB drive, put the drive in the CHIP USB host port, then boot the board through FEL with the matching U-Boot binary. Nothing is written to NAND.

All variants install the kernel from the base suite (trixie's 6.12 LTS). The 7.x kernel from `trixie-backports` is not usable here: its rewritten sunxi NAND driver misreads the SLC-mode UBI volume and boot hangs on a UBIFS ECC error, so the backports kernel stays opt-in. Set `KERNEL_SUITE` in the environment, or the `POCKETCHIP_KERNEL_SUITE` repository variable in Actions, to another suite such as `sid`; `none` explicitly selects the base suite's kernel. The base package set already includes `openssh-server` (enabled at boot), `openssh-client`, NetworkManager, `git`, `tmux`, `neovim`/`vim`, `curl`/`wget`, `htop`, `rsync`, `zstd`, `zip`/`unzip`, and the usual diagnostics.

To keep the NAND image small, packages are installed with dpkg path filters that drop `/usr/share/doc` (copyright files are kept) and all translations except English and the two Chinese locales. The filters are removed at the end of the build, so installing packages on the running device behaves normally. The image ships without SSH host keys: `pocketchip-ssh-hostkeys.service` runs `ssh-keygen -A` on first boot so every device gets its own identity. The build also removes the compiler toolchain left behind by the variant native builds, all device trees except the CHIP tree, and the unused `rtw89` firmware; the wallpaper is set with `xwallpaper` instead of `feh`, which avoids pulling in Ghostscript and its fonts. Since nothing on the device can compile, `/etc/pip.conf` sets `only-binary = :all:` so `pip` uses prebuilt wheels (armv7l where a project publishes them) and fails loudly instead of attempting a source build; pure-Python sdists can still be installed by passing `--no-binary :all:`.

## Building in GitHub Actions

`.github/workflows/build.yml` builds the variants in parallel on `ubuntu-24.04` runners. Run it from **Actions → build images → Run workflow**; pick `both`, `pocketchip`, `desktop`, or `server`. Pushing a `v*` tag also builds all images and attaches the USB images to the GitHub release.

Each job produces two artifacts:

- `image-<variant>`: `build/images/<variant>-debian-trixie-armhf.img.zst` and its `.sha256`.
- `boot-<variant>`: `u-boot-sunxi-with-spl.bin` plus the built DTBs/DTBOs.

The workflow installs `qemu-user-static` and registers `qemu-arm` binfmt so the armhf chroot can run package maintainer scripts on the x86 runner. Upstream checkouts (U-Boot, CHIP-linux, CHIP-dt-overlays, ...) are cached between runs. Repository variable `POCKETCHIP_TIMEZONE` overrides the default `Asia/Shanghai`, and `POCKETCHIP_KERNEL_SUITE` overrides the default `none` kernel suite selection (the base suite's kernel).

## Building locally

The build host must be Linux; the scripts use loop devices, `chroot`, GNU `find -printf`, and qemu binfmt. On Debian/Ubuntu install the dependency list from the main README, then:

```sh
./scripts/check-host.sh
./scripts/fetch-upstreams.sh

# PocketCHIP variant
./scripts/build-mainline-uboot.sh
./scripts/build-pocketchip-dtbo.sh
./scripts/variants/prepare-extras.sh pocketchip
sudo env \
  POCKETCHIP_EXTRA_PACKAGES="$(grep -vE '^[[:space:]]*(#|$)' configs/variants/pocketchip.packages | tr '\n' ' ')" \
  POCKETCHIP_EXTRAS_DIR="$PWD/build/extras" \
  POCKETCHIP_POST_INSTALL="$PWD/scripts/variants/pocketchip-post-install.sh" \
  ./scripts/build-rootfs.sh
sudo env SIZE_MB=4096 \
  DTBO="$PWD/build/dtbo/pocketchip-v73-mainline.dtbo" \
  MERGED_DTB="$PWD/build/dtbo/sun5i-r8-pocketchip.dtb" \
  DTB_NAME=sun5i-r8-pocketchip.dtb \
  ./scripts/build-usb-image.sh
```

For the Desktop CHIP variant, replace the DT steps with the HDMI overlay and use the desktop package list and post-install script:

```sh
SOURCE_DTSO="$PWD/dts/chip-hdmi.dts" \
OUT_DTBO="$PWD/build/dtbo/dip-hdmi.dtbo" \
OUT_DTB="$PWD/build/dtbo/sun5i-r8-chip-hdmi.dtb" \
  ./scripts/build-pocketchip-dtbo.sh

./scripts/variants/prepare-extras.sh desktop
sudo env \
  POCKETCHIP_EXTRA_PACKAGES="$(grep -vE '^[[:space:]]*(#|$)' configs/variants/desktop.packages | tr '\n' ' ')" \
  POCKETCHIP_EXTRAS_DIR="$PWD/build/extras" \
  POCKETCHIP_POST_INSTALL="$PWD/scripts/variants/desktop-post-install.sh" \
  ./scripts/build-rootfs.sh
sudo env SIZE_MB=4096 \
  MERGED_DTB="$PWD/build/dtbo/sun5i-r8-chip-hdmi.dtb" \
  DTB_NAME=sun5i-r8-chip-hdmi.dtb \
  ./scripts/build-usb-image.sh
```

For the Server CHIP variant (bare board, no desktop), build the NAND SLC installer with the plain `sun5i-r8-chip` device tree. The variant keeps `build-essential`, the kernel headers and the debug tools instead of purging them after the image build:

```sh
./scripts/build-sunxi-tools-misc.sh
./scripts/build-chip-mtd-utils.sh
make uboot-legacy-mlc-pc-slc

./scripts/variants/prepare-extras.sh server
sudo env \
  POCKETCHIP_EXTRA_PACKAGES="$(grep -vE '^[[:space:]]*(#|$)' configs/variants/server.packages | tr '\n' ' ')" \
  POCKETCHIP_EXTRAS_DIR="$PWD/build/extras" \
  POCKETCHIP_POST_INSTALL="$PWD/scripts/variants/server-post-install.sh" \
  POCKETCHIP_BOOT_TO_I3=0 \
  POCKETCHIP_AUTOLOGIN_TTY1=0 \
  POCKETCHIP_KEEP_TOOLCHAIN=1 \
  ./scripts/build-rootfs.sh

sudo make nand-image-server-slc
sudo make nand-rescue-initramfs-server-usb-slc
```

The server image boots to a serial getty and SSH, with hostname `chip-server`. NetworkManager starts without credentials; connect it over the UART console with `nmcli device wifi connect <SSID> password <PSK>`.

## Flashing

The Server CHIP variant is NAND-only: write the `nand-server` installer with the rescue flow in `docs/nand.md`, not with the USB instructions below.


1. Write the image to a USB drive (the CHIP boots the rootfs from it):

   ```sh
   zstd -d --stdout pocketchip-debian-trixie-armhf.img.zst | \
     sudo dd of=/dev/sdX bs=4M conv=fsync status=progress
   ```

2. Put the drive in the CHIP USB host port and connect the micro-USB data port to the build host.

3. Ground the `FEL` pad, power-cycle the board, and confirm the host sees `1f3a:efe8` (`sunxi-fel ver`). See `docs/fel-mode.md`.

4. Load U-Boot:

   ```sh
   sudo sunxi-fel uboot u-boot-sunxi-with-spl.bin
   ```

U-Boot then boots the kernel and initrd from the USB rootfs. Keep a 3.3 V UART adapter attached for the first boot.

On macOS there is no Homebrew `sunxi-tools` formula. Docker Desktop cannot pass USB devices into a container, so a container is not a shortcut for this step either.

### macOS FEL toolchain

`sunxi-fel` needs both libusb and libfdt. With Homebrew's `libusb` present, build a static libfdt from dtc and link it statically:

```sh
mkdir -p ~/.local/src ~/.local/bin

git clone --depth 1 https://git.kernel.org/pub/scm/utils/dtc/dtc.git ~/.local/src/dtc
make -C ~/.local/src/dtc NO_PYTHON=1 NO_YAML=1 WARNINGS= libfdt/libfdt.a

git clone --depth 1 https://github.com/linux-sunxi/sunxi-tools.git ~/.local/src/sunxi-tools
make -C ~/.local/src/sunxi-tools sunxi-fel \
  LIBFDT_CFLAGS="-I$HOME/.local/src/dtc/libfdt" \
  LIBFDT_LIBS="$HOME/.local/src/dtc/libfdt/libfdt.a"
install -m 0755 ~/.local/src/sunxi-tools/sunxi-fel ~/.local/bin/
```

Make sure `~/.local/bin` is on `PATH`, then verify with `sunxi-fel` (it prints usage without a device). `sunxi-fel version` only works once a device is in FEL mode.

## Variant notes

### PocketCHIP

- `~/.xinitrc` starts LXDE through the image's own `/usr/local/bin/startlxde`. Debian 13's `lxde-common` no longer ships that wrapper or an LXDE session profile, and a bare `lxsession` starts no window manager at all; the profile lives in `/etc/xdg/lxsession/LXDE/` (`desktop.conf` selects Openbox, `autostart` launches `lxpanel` and `pcmanfm --desktop`; the tray applets come from their own XDG autostart entries). The bottom lxpanel is 28 px high with 24 px icons: application menu, quick-launch buttons for Terminal, PCManFM, Mousepad and Optional toolkits, the task list, the Wi-Fi/Bluetooth tray, battery monitor and the clock. The menu also exposes PICO-8, SunVox, brightness/volume and the LXDE settings tools. Windows use the `PocketCHIP` Openbox theme: 24 px close/maximize/iconify buttons in a 30 px titlebar, a dark Gruvbox-like palette, a matching right-click menu and a `Terminus 10` UI font. The desktop carries a shipped wallpaper, pcmanfm uses single click, and GTK3 gets larger buttons and scrollbar sliders for touch. The menu includes a calculator, image viewer, archive manager, task manager, sticky notes, PDF viewer, screenshot tool and window control (`wmctrl`).
- Touch calibration, lock, reboot and power off stay available through `pocketchip-touch-calibrate`, `i3lock` and `pocketchip-power`; the panel menu has Run and Logout entries. The Logout dialog also reboots and powers off.
- `sun4i_ts` reads `allwinner,filter-type` only at probe time, and the NAND boot DTB is in a read-only slot. The image ships a small `pocketchip_ts_filter` module plus `pocketchip-touch-filter` so filter types can be compared on a running system: `sudo pocketchip-touch-filter 1` (5-sample median, 3-sample average), `3` (16/8, the old default), or `0`/`2`. The module is not loaded by default; the DTB value stays authoritative until it is loaded.
- LXDE starts `pocketchip-gestures` (`lisgd`) for one-finger edge swipes: left edge to the right goes back, right edge to the left goes forward, bottom edge up pages down and top edge down pages up. The same calibration matrix is exported as the `LIBINPUT_CALIBRATION_MATRIX` udev property, because lisgd reads evdev through its own libinput context and does not see Xorg's `CalibrationMatrix` option.
- The `chip` account boots without a password, so the image grants `%pocketchip-setup` full `NOPASSWD` sudo and lets any local active session power off, reboot or suspend through polkit. Without those two rules `sudo` asks for a password that does not exist and the shutdown dialog fails with "Interactive authentication required".
- The `i3` session is still installed as a fallback. To use it, edit `~/.xinitrc` and replace `startlxde` with `i3`.
- `pocketchip-batt` is compiled into the image and its unit is installed, but it is **not enabled**: on a mainline kernel `upower` already reports the AXP209 battery through the kernel driver, and the daemon writes to the same I2C device. Enable it manually with `sudo systemctl enable --now pocketchip-one` if you need the legacy `/usr/lib/pocketchip-batt` files.
- PICO-8 and SunVox are proprietary binaries downloaded from their upstream URLs at build time. They are not redistributed by this repository.

### Optional toolkits

The default image omits the security, OSINT and browser packages so the NAND rootfs stays small. `pocketchip-toolkits` installs them on demand, by group, from the LXDE menu (or `sudo -n pocketchip-toolkits menu`): `browser` (netsurf-gtk and firefox-esr), `media` (`mpv`, `yt-dlp`), `net` (`arping`, `hping3`, `masscan`, `p0f`, `tcpflow`, `sslscan`, `testssl.sh`, `python3-scapy`), `wireless` (`aircrack-ng`, `hcxdumptool`/`hcxtools`, `macchanger`), `forensics` (`binwalk`, `foremost`, `upx-ucl`, `yara`, `john`), `web` (`gobuster`, `sqlmap`, `wafw00f`), `osint` (`ddgr`, `dnsenum`, `dnsrecon`, `fierce`, `recon-ng`, `python3-shodan`, `python3-censys`, `whois`) and `pentest` (`bettercap`, `crunch`, `dsniff`, `ettercap-text-only`, `ncrack`, `proxychains4`). `nmap`, `tcpdump`, `bluez`, `iw` and `wpa_supplicant` stay in the base set.

The `osint` group covers data collection. `theHarvester` cannot be installed here: it is not packaged for Debian, every 4.x release depends on Playwright, and Playwright publishes no 32-bit ARM build, so the dependency is unavailable regardless of the Python version. `recon-ng` covers the same collection stage; Shodan and Censys need your own API keys.

The onboard RTL8723BS radio is 2.4 GHz only, its staging driver has weak monitor-mode support and no injection, so the wireless tools are only fully useful with a USB adapter that supports monitor mode and injection. `metasploit-framework`, `responder`, `impacket-scripts`, `seclists` and `searchsploit` are Kali packages and are not in Debian armhf; Metasploit would also need Ruby and PostgreSQL and would be unusable on this CPU and RAM budget. Heavier Debian tools such as `wifite`, `tshark`, `whatweb`, `ffuf`, `smbmap`, `python3-impacket`, `hydra`, `medusa`, `sleuthkit`, `testdisk`, `gdb` and `ubertooth` are left out of the groups, and can be added to `configs/variants/pocketchip.packages` when building a USB-only image.

### Desktop CHIP

- `~/.xinitrc` starts `startxfce4`.
- The PocketCHIP console keymap service is masked, because it would remap a USB keyboard with the matrix-keyboard layout.
- The PocketCHIP touch calibration Xorg snippet is removed.
- Debian's `linux-image-armmp` does **not** enable `CONFIG_DRM_I2C_CH7033`, the driver for the CHIP HDMI adapter bridge, and it also leaves the dumb VGA bridge driver off. The image therefore builds the upstream `chrontel-ch7033.c` as an out-of-tree module against the installed `linux-headers-armmp` and loads it through `/etc/modules-load.d/ch7033.conf`. This path is untested on hardware; verify it with a UART console before relying on HDMI.
- `dts/chip-hdmi.dts` is a local copy of the upstream overlay with two fixes for mainline: the pinmux label is `i2c1_pins` (upstream still says `i2c1_pins_a`) and the alias points at `/soc/i2c@1c2b000`. The upstream overlay fails to apply with `FDT_ERR_NOTFOUND` on current U-Boot/kernel device trees.
- The CH7033 HDMI bridge does not always provide usable EDID. If the panel comes up at the wrong size, set the mode once from an XFCE terminal:

  ```sh
  xrandr --output HDMI-1 --mode 1280x720
  ```
