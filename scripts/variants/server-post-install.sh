#!/usr/bin/env bash
# Runs inside the armhf chroot, as root, at the end of build-rootfs.sh.
#
# The server variant targets a bare CHIP used as a headless development board:
# no desktop session, no PocketCHIP touch/keyboard services, SSH and a serial
# console instead.
set -euo pipefail

user="${1:-chip}"
home="$(getent passwd "$user" | cut -d: -f6)"
extras=/opt/pocketchip-extras

[[ -n "$home" && -d "$home" ]] || { printf 'error: no home for %s\n' "$user" >&2; exit 1; }

# The build normally writes this from POCKETCHIP_BOOT_TO_I3=0; enforce it here
# as well so a manual build without the variable stays headless.
if [[ -f /etc/default/pocketchip-ui ]]; then
  sed -i 's/^POCKETCHIP_BOOT_TO_I3=.*/POCKETCHIP_BOOT_TO_I3=0/' \
    /etc/default/pocketchip-ui
fi
rm -f /etc/systemd/system/getty@tty1.service.d/autologin.conf

# There is no TCA8418 matrix keyboard or resistive touchscreen on a bare CHIP.
ln -sfn /dev/null /etc/systemd/system/pocketchip-keymap.service
ln -sfn /dev/null /etc/systemd/system/pocketchip-keyboard-rebind.service
rm -f /etc/X11/xorg.conf.d/40-pocketchip-touch.conf

# Login over the 3.3 V UART header as well as SSH.
install -d -m 0755 /etc/systemd/system/getty.target.wants
ln -sf /lib/systemd/system/serial-getty@.service \
  /etc/systemd/system/getty.target.wants/serial-getty@ttyS0.service

printf 'chip-server\n' > /etc/hostname
if grep -q '^127\.0\.1\.1' /etc/hosts; then
  sed -i 's/^127\.0\.1\.1.*/127.0.1.1\tchip-server/' /etc/hosts
else
  printf '127.0.1.1\tchip-server\n' >> /etc/hosts
fi

rm -rf "$extras"

printf 'server variant installed for %s\n' "$user"
