{ lib, stdenv, meson, cmake, ninja, pkg-config, wayland-scanner, wayland, wayland-protocols,
  libglvnd, freetype, fontconfig, cairo, pango, harfbuzz, libxkbcommon, glib,
  nlohmann_json, tomlplusplus, libwebp, libjpeg, libpng, zlib, stb, fetchFromGitHub, autoAddDriverRunpath, makeWrapper,
  ffmpeg-headless, libpulseaudio, yt-dlp, hellwal, curl, libsecret, wl-clipboard, xdg-utils, dbus, withHellwal ? true }:
stdenv.mkDerivation {
  pname = "ballpaper";
  version = "0.1.0";
  src = lib.cleanSourceWith {
    src = ./..;
    filter = path: type: lib.cleanSourceFilter path type
      && !(lib.elem (baseNameOf path) [ "build" "build-codeql" "result" ".git" "__pycache__" "website" ".github" ]);
  };
  nativeBuildInputs = [ meson cmake ninja pkg-config wayland-scanner autoAddDriverRunpath makeWrapper ];
  # CMake is used only by the Meson libwebp subproject.
  dontUseCmakeConfigure = true;
  # System libwebp is only the independent pixel-test reference; Meson overrides
  # the application dependency with the bundled static library.
  buildInputs = [ wayland wayland-protocols libglvnd freetype fontconfig cairo pango
    harfbuzz libxkbcommon glib nlohmann_json tomlplusplus libwebp libjpeg libpng zlib curl libsecret ffmpeg-headless libpulseaudio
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
    wrapProgram $out/bin/ballpaper --prefix PATH : ${lib.makeBinPath ([ ffmpeg-headless yt-dlp wl-clipboard xdg-utils ] ++ lib.optionals withHellwal [ hellwal ])}
    wrapProgram $out/bin/ballpaperd --prefix PATH : ${lib.makeBinPath ([ ffmpeg-headless ] ++ lib.optionals withHellwal [ hellwal ])}
    wrapProgram $out/bin/ballpaperctl --prefix PATH : ${lib.makeBinPath ([ ffmpeg-headless yt-dlp ] ++ lib.optionals withHellwal [ hellwal ])}
  '';
  meta = { description = "Native Wayland wallpaper browser"; license = with lib.licenses; [ mit bsd3 ];
    platforms = lib.platforms.linux; mainProgram = "ballpaper"; };
}
