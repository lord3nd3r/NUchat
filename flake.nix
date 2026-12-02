{
  description = "NUchat, a modern Qt 6 / QML IRC client";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
  };

  outputs = { self, nixpkgs }:
    let
      inherit (nixpkgs) lib;
      # Linux is tested in-tree; Darwin is offered so `nix run` can work there
      # too, but it is not built in CI.
      systems = [
        "x86_64-linux"
        "aarch64-linux"
        "x86_64-darwin"
        "aarch64-darwin"
      ];
      forAllSystems = lib.genAttrs systems;

      # No-op for CMake's install(CODE) that always runs gtk-update-icon-cache.
      # The command is optional (ERROR_QUIET) but a missing binary can still
      # abort `cmake --install` depending on the CMake version.
      gtkIconCacheNoop = pkgs: pkgs.writeShellScriptBin "gtk-update-icon-cache" ''
        exit 0
      '';

      nuchat = pkgs: pkgs.stdenv.mkDerivation {
        pname = "nuchat";
        version = "1.7.5";

        src = self;

        nativeBuildInputs = with pkgs; [
          cmake
          ninja
          pkg-config
          qt6.wrapQtAppsHook
        ] ++ lib.optionals stdenv.hostPlatform.isLinux [
          (gtkIconCacheNoop pkgs)
        ];

        buildInputs = with pkgs; [
          qt6.qtbase
          qt6.qtdeclarative
          kdePackages.qtkeychain
          lua5_4
          python3
          openssl
          hunspell
        ] ++ lib.optionals stdenv.hostPlatform.isLinux [
          qt6.qtwayland
        ];

        cmakeFlags = [
          "-DNUCHAT_REQUIRE_KEYCHAIN=ON"
        ];

        # Hunspell otherwise looks in FHS paths that do not exist on NixOS.
        qtWrapperArgs = [
          "--set-default DICPATH ${pkgs.hunspellDicts.en_US}/share/hunspell"
        ];

        meta = {
          description = "A modern, full-featured IRC client built with Qt 6 and QML";
          homepage = "https://github.com/lord3nd3r/NUchat";
          license = lib.licenses.gpl3Only;
          platforms = lib.platforms.linux ++ lib.platforms.darwin;
          mainProgram = "nuchat";
        };
      };
    in
    {
      packages = forAllSystems (system:
        let
          pkgs = import nixpkgs { inherit system; };
          pkg = nuchat pkgs;
        in {
          default = pkg;
          nuchat = pkg;
        });

      apps = forAllSystems (system: {
        default = {
          type = "app";
          program = "${self.packages.${system}.default}/bin/nuchat";
          meta.description = "NUchat IRC client";
        };
      });

      devShells = forAllSystems (system:
        let
          pkgs = import nixpkgs { inherit system; };
        in {
          default = pkgs.mkShell {
            inputsFrom = [ self.packages.${system}.default ];
          };
        });

      overlays.default = final: prev: {
        nuchat = nuchat final;
      };

      checks = forAllSystems (system: {
        nuchat = self.packages.${system}.default;
      });
    };
}
