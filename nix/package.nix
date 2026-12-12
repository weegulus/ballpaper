{ lib, stdenv, meson, ninja, pkg-config, wayland-scanner, wayland, wayland-protocols,
  libglvnd, freetype, fontconfig, cairo, pango, harfbuzz, libxkbcommon, glib,
  nlohmann_json, tomlplusplus, libwebp, stb, fetchFromGitHub, autoAddDriverRunpath, makeWrapper,
  mpvpaper, ffmpeg-headless, hellwal, curl, libsecret, wl-clipboard, xdg-utils, dbus }:
stdenv.mkDerivation {
  pname = "ballpaper";
  version = "0.1.0";
  src = lib.cleanSourceWith {
    src = ./..;
    filter = path: type: lib.cleanSourceFilter path type
      && !(lib.elem (baseNameOf path) [ "build" "build-codeql" "result" ".git" "__pycache__" "website" ".github" ]);
  };
  nativeBuildInputs = [ meson ninja pkg-config wayland-scanner autoAddDriverRunpath makeWrapper ];
  buildInputs = [ wayland wayland-protocols libglvnd freetype fontconfig cairo pango
    harfbuzz libxkbcommon glib nlohmann_json tomlplusplus libwebp curl libsecret
    (stb.overrideAttrs (_: {
      version = "unstable-2025-10-26";
      src = fetchFromGitHub {
        owner = "nothings"; repo = "stb";
        rev = "f1c79c02822848a9bed4315b12c8c8f3761e1296";
        hash = "sha256-BlyXJtAI7WqXCTT3ylww8zoG0hBxaojJnQDvdQOXJPE=";
      };
    }))
  ];
  nativeCheckInputs = [ dbus ];
  doCheck = true;
  postFixup = ''
    wrapProgram $out/bin/ballpaper --prefix PATH : ${lib.makeBinPath [ mpvpaper ffmpeg-headless hellwal wl-clipboard xdg-utils ]}
    wrapProgram $out/bin/ballpaperd --prefix PATH : ${lib.makeBinPath [ mpvpaper ffmpeg-headless hellwal ]}
    wrapProgram $out/bin/ballpaperctl --prefix PATH : ${lib.makeBinPath [ ffmpeg-headless hellwal ]}
  '';
  meta = { description = "Native Wayland wallpaper browser"; license = lib.licenses.mit;
    platforms = lib.platforms.linux; mainProgram = "ballpaper"; };
}
