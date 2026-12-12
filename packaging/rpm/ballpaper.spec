Name:           ballpaper
Version:        0.1.0
Release:        1%{?dist}
Summary:        Native Wayland wallpaper browser and engine
License:        MIT
URL:            https://ballpaper.dev
Source0:        ballpaper-source.tar.gz
BuildRequires:  gcc-c++
BuildRequires:  meson
BuildRequires:  ninja-build
BuildRequires:  python3
BuildRequires:  /usr/bin/dbus-daemon
BuildRequires:  pkgconfig(wayland-client)
BuildRequires:  pkgconfig(wayland-egl)
BuildRequires:  pkgconfig(wayland-scanner)
BuildRequires:  pkgconfig(wayland-protocols) >= 1.31
BuildRequires:  pkgconfig(egl)
BuildRequires:  pkgconfig(glesv2)
BuildRequires:  pkgconfig(freetype2)
BuildRequires:  pkgconfig(fontconfig)
BuildRequires:  pkgconfig(cairo)
BuildRequires:  pkgconfig(pango)
BuildRequires:  pkgconfig(pangocairo)
BuildRequires:  pkgconfig(pangoft2)
BuildRequires:  pkgconfig(harfbuzz)
BuildRequires:  pkgconfig(xkbcommon)
BuildRequires:  pkgconfig(glib-2.0)
BuildRequires:  pkgconfig(gio-2.0)
BuildRequires:  pkgconfig(nlohmann_json)
BuildRequires:  pkgconfig(tomlplusplus)
BuildRequires:  pkgconfig(libwebp)
BuildRequires:  pkgconfig(libcurl)
BuildRequires:  pkgconfig(libsecret-1)
BuildRequires:  stb-devel
Recommends:     wl-clipboard
Recommends:     xdg-utils
Recommends:     dejavu-sans-fonts
Suggests:       mpvpaper
Suggests:       hellwal

%description
Browse wallpapers and apply images and transitions in your existing Wayland
session. Video wallpapers require mpvpaper and FFmpeg; generating palettes
requires Hellwal. Noctalia palette following is optional.

%prep
%autosetup -n ballpaper-checkout

%build
%meson --buildtype=release -Db_lto=false
%meson_build

%check
%meson_test

%install
%meson_install

%files
%{_bindir}/ballpaper
%{_bindir}/ballpaperd
%{_bindir}/ballpaperctl
%{_bindir}/ballpaper-helper
%{_datadir}/ballpaper/
%{_datadir}/applications/ballpaper.desktop
%{_datadir}/icons/hicolor/scalable/apps/ballpaper.svg
%doc %{_datadir}/doc/ballpaper/
%license %{_datadir}/licenses/ballpaper/
