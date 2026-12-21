#!/usr/bin/env bash
set -euo pipefail
[[ -f /.dockerenv && $EUID == 0 ]] || { echo 'Run native.sh, not this script on the host.' >&2; exit 1; }
format=${1:?}
case "$format" in
    deb)
        export DEBIAN_FRONTEND=noninteractive
        apt-get update
        apt-get install -y --no-install-recommends /packages/ballpaper_*.deb
        dpkg --verify ballpaper
        ;;
    rpm)
        dnf install -y --setopt=install_weak_deps=False /packages/ballpaper-*.rpm
        rpm --verify ballpaper
        ;;
    arch)
        sed -i 's@usr/share/doc/\*@@g' /etc/pacman.conf
        # Docker supplies isolation; pacman's nested network namespace is unavailable.
        sed -i '/^\[options\]/a DisableSandboxNetwork' /etc/pacman.conf
        pacman -Syu --noconfirm
        pacman -U --noconfirm /packages/ballpaper-*.pkg.tar.zst
        pacman -Qkk ballpaper
        ;;
    *) exit 1 ;;
esac
for executable in ballpaper ballpaperd ballpaperctl ballpaper-helper; do
    libraries=$(ldd "/usr/bin/$executable")
    printf '%s\n' "$libraries"
    if grep -F 'not found' <<< "$libraries"; then exit 1; fi
done
for executable in ballpaper ballpaperd ballpaperctl; do "$executable" --help > /dev/null; done
test -s /usr/share/applications/ballpaper.desktop
test -s /usr/share/ballpaper/assets/fonts/noctalia-tabler.ttf
test -s /usr/share/ballpaper/transitions/studio/environment.rgba
test -s /usr/share/licenses/ballpaper/LICENSE
case "$format" in
    deb) apt-get install -y --no-install-recommends python3 binutils sway grim wtype libgl1-mesa-dri fonts-dejavu-core desktop-file-utils ;;
    rpm) dnf install -y --setopt=install_weak_deps=False python3 binutils sway grim wtype mesa-dri-drivers dejavu-sans-fonts desktop-file-utils shadow-utils util-linux ;;
    arch) pacman -S --noconfirm --needed python binutils sway grim wtype mesa ttf-dejavu desktop-file-utils qemu-user ;;
esac
python3 /source/scripts/ci/check-webp.py /usr/bin/ballpaper /usr/bin/ballpaperd /usr/bin/ballpaperctl /usr/bin/ballpaper-portal
test -s /usr/share/licenses/ballpaper/libwebp-COPYING
test -s /usr/share/licenses/ballpaper/libwebp-PATENTS
if [[ "$format" == arch ]]; then
    # Native smoke tests can hide -march=native mistakes when build and test use
    # the same runner. Nehalem has no AVX/AVX2/AVX-512; fail before publishing.
    for executable in ballpaper ballpaperd ballpaperctl; do
        qemu-x86_64 -cpu Nehalem "/usr/bin/$executable" --help > /dev/null
    done
    # Exercise the codec, not just --help: generic DSP code must run without AVX.
    /output/recipe/webp-pixels generate /output/cpu-fixtures
    for source in /output/cpu-fixtures/*.webp; do
        for size in 17 256; do
            /output/recipe/webp-pixels "$source" "$size" /output/cpu-native.pixels
            qemu-x86_64 -cpu Nehalem /output/recipe/webp-pixels "$source" "$size" /output/cpu-nehalem.pixels
            cmp /output/cpu-native.pixels /output/cpu-nehalem.pixels
        done
    done
    printf '%s\n' 'Installed commands and 40 decoder comparisons passed on the no-AVX Nehalem CPU model.' > /output/cpu-check.txt
fi
# Arch's Sway carries CAP_SYS_NICE, outside Docker's capability bounding set.
# The headless compositor needs no elevated capabilities in this disposable container.
if command -v getcap > /dev/null && [[ -n $(getcap /usr/bin/sway) ]]; then
    setcap -r /usr/bin/sway
fi
desktop-file-validate /usr/share/applications/ballpaper.desktop
useradd --create-home smoke
mkdir -p /output/smoke
chown smoke:smoke /output/smoke
runuser -u smoke -- env BALLPAPER_TEST_BIN=/usr/bin python3 /source/tests/native_package.py /output/smoke
