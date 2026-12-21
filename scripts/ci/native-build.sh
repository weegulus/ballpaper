#!/usr/bin/env bash
set -euo pipefail
[[ -f /.dockerenv && $EUID == 0 ]] || { echo 'Run native.sh, not this script on the host.' >&2; exit 1; }
format=${1:?}
case "$format" in
    deb)
        export DEBIAN_FRONTEND=noninteractive
        apt-get update
        apt-get install -y --no-install-recommends build-essential debhelper devscripts python3 ca-certificates
        ;;
    rpm) dnf install -y rpm-build rpmdevtools python3 tar gzip shadow-utils ;;
    arch)
        # Docker supplies isolation; pacman's nested network namespace is unavailable.
        sed -i '/^\[options\]/a DisableSandboxNetwork' /etc/pacman.conf
        pacman -Syu --noconfirm --needed base-devel python
        ;;
    *) exit 1 ;;
esac
mkdir -p /build /output/packages /output/recipe
python3 - <<'PY'
import hashlib,json,re
from pathlib import Path
m=json.loads(Path('/input/source.json').read_text())
assert re.fullmatch(r'[0-9a-f]{40}',m['commit'])
assert re.fullmatch(r'[0-9]{14}',m['timestamp'])
assert re.fullmatch(r'[0-9]+\.[0-9]+\.[0-9]+',m['version'])
assert hashlib.sha256(Path('/input/source.tar.gz').read_bytes()).hexdigest()==m['sha256']
Path('/build/version').write_text(m['version'])
Path('/build/snapshot').write_text(m['timestamp']+'.git'+m['commit'][:12])
Path('/build/epoch').write_text(str(m['epoch']))
PY
version=$(cat /build/version)
snapshot=$(cat /build/snapshot)
export SOURCE_DATE_EPOCH
SOURCE_DATE_EPOCH=$(cat /build/epoch)
tar -xzf /input/source.tar.gz -C /build
case "$format" in
    deb)
        cd /build/ballpaper-checkout
        cp -a packaging/debian debian
        DEBFULLNAME='Ballpaper maintainers' DEBEMAIL='weegulus@users.noreply.github.com' \
            dch --newversion "$version+git$snapshot-1~${PACKAGE_TARGET:?}" --distribution unstable 'Build exact CI source snapshot.'
        apt-get -y --no-install-recommends build-dep .
        cp -a debian/. /output/recipe/
        DEB_BUILD_OPTIONS="parallel=${CI_JOBS:-2} noddebs" dpkg-buildpackage -b -us -uc
        cp /build/ballpaper_*_amd64.deb /output/packages/
        ;;
    rpm)
        mkdir -p /build/rpm/{SOURCES,SPECS}
        cp /input/source.tar.gz /build/rpm/SOURCES/ballpaper-source.tar.gz
        spec=/build/rpm/SPECS/ballpaper.spec
        cp /build/ballpaper-checkout/packaging/rpm/ballpaper.spec "$spec"
        sed -i -e "s/^Version:.*/Version:        $version/" -e "s/^Release:.*/Release:        1.$snapshot%{?dist}/" "$spec"
        rpmspec -q --buildrequires "$spec" > /build/dependencies
        mapfile -t dependencies < /build/dependencies
        dnf install -y "${dependencies[@]}"
        rpmbuild -bb --define '_topdir /build/rpm' --define "_smp_mflags -j${CI_JOBS:-2}" \
            --define 'debug_package %{nil}' "$spec"
        cp /build/rpm/RPMS/x86_64/ballpaper-[0-9]*.x86_64.rpm /output/packages/
        cp "$spec" /output/recipe/
        ;;
    arch)
        mkdir -p /build/arch
        cp /build/ballpaper-checkout/packaging/arch/PKGBUILD /build/arch/
        cp /input/source.tar.gz /build/arch/ballpaper-source.tar.gz
        checksum=$(python3 -c 'import json;print(json.load(open("/input/source.json"))["sha256"])')
        sed -i -e "s/^pkgver=.*/pkgver=$version.r$snapshot/" -e "s/CHECKOUT_SHA256/$checksum/" /build/arch/PKGBUILD
        useradd --create-home builder
        chown -R builder:builder /build/arch
        cd /build/arch
        runuser -u builder -- makepkg --printsrcinfo > /output/recipe/SRCINFO
        mapfile -t dependencies < <(awk '($1 == "depends" || $1 == "makedepends" || $1 == "checkdepends") {print $3}' /output/recipe/SRCINFO)
        # A provider such as CachyOS's zlib-ng-compat satisfies zlib, and installing zlib by name would conflict with it.
        mapfile -t missing < <(pacman -T "${dependencies[@]}" || true)
        if ((${#missing[@]})); then pacman -S --noconfirm --needed "${missing[@]}"; fi
        runuser -u builder -- env CI_JOBS="${CI_JOBS:-2}" SOURCE_DATE_EPOCH="$SOURCE_DATE_EPOCH" makepkg --noconfirm
        cp /build/arch/ballpaper-*.pkg.tar.zst /output/packages/
        cp PKGBUILD /output/recipe/
        cp /build/arch/src/build/compile_commands.json /output/recipe/
        cp /build/arch/src/build/webp-pixels /output/recipe/
        cp /build/arch/src/build/subprojects/libwebp-1.6.0/cmake-build/compile_commands.json /output/recipe/webp-compile-commands.json
        ;;
esac
