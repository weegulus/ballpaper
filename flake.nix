{
  description = "Ballpaper — native Wayland wallpaper browser and engine";
  inputs.nixpkgs.url = "https://channels.nixos.org/nixos-unstable/nixexprs.tar.zst";
  nixConfig = {
    extra-substituters = [ "https://ballpaper.cachix.org" ];
    extra-trusted-public-keys = [ "ballpaper.cachix.org-1:XhJnt1KPeyWl67tcyySAl2XDNL0b1qupcdUGHPSld8Y=" ];
  };
  outputs = { self, nixpkgs }: let
    systems = [ "x86_64-linux" "aarch64-linux" ];
    each = f: nixpkgs.lib.genAttrs systems (system: f nixpkgs.legacyPackages.${system});
  in {
    packages = each (pkgs: { default = pkgs.callPackage ./nix/package.nix {}; });
    checks = each (pkgs: {
      package = self.packages.${pkgs.stdenv.hostPlatform.system}.default;
      installed = pkgs.runCommand "ballpaper-installed-check" {} ''
        for command in ballpaper ballpaperd ballpaperctl; do
          ${self.packages.${pkgs.stdenv.hostPlatform.system}.default}/bin/$command --help > /dev/null
        done
        # Legacy aliases collide with other applications, including GNOME Papers.
        for command in papers papersd papersctl; do
          test ! -e ${self.packages.${pkgs.stdenv.hostPlatform.system}.default}/bin/$command
          test ! -L ${self.packages.${pkgs.stdenv.hostPlatform.system}.default}/bin/$command
        done
        test -x ${self.packages.${pkgs.stdenv.hostPlatform.system}.default}/bin/ballpaper-helper
        test -f ${self.packages.${pkgs.stdenv.hostPlatform.system}.default}/share/applications/ballpaper.desktop
        touch "$out"
      '';
    });
    devShells = each (pkgs: { default = pkgs.mkShell {
      inputsFrom = [ (pkgs.callPackage ./nix/package.nix {}) ];
      packages = with pkgs; [ python3 sway grim wtype mpvpaper ffmpeg-headless hellwal wl-clipboard ];
      shellHook = ''export BALLPAPER_LIBRARY_ASSETS_DIR="$PWD/vendor/noctalia-ui/assets"'';
    };
    ci = pkgs.mkShell {
      inputsFrom = [ (pkgs.callPackage ./nix/package.nix {}) ];
      # The test harness owns the headless session. Sway's desktop wrapper starts
      # D-Bus with /etc/dbus-1/session.conf, which a Nix-on-Ubuntu runner lacks.
      packages = with pkgs; [ python3 sway-unwrapped grim wtype mpvpaper ffmpeg-headless hellwal wl-clipboard
        actionlint shellcheck gitleaks ];
      LIBGL_ALWAYS_SOFTWARE = "1";
      __EGL_VENDOR_LIBRARY_FILENAMES = "${pkgs.mesa}/share/glvnd/egl_vendor.d/50_mesa.json";
      LIBGL_DRIVERS_PATH = "${pkgs.mesa}/lib/dri";
      FONTCONFIG_FILE = pkgs.makeFontsConf { fontDirectories = [ pkgs.dejavu_fonts ]; };
    };
    });
    apps = nixpkgs.lib.genAttrs systems (system: { default = {
      type = "app"; program = "${self.packages.${system}.default}/bin/ballpaper";
    }; });
  };
}
