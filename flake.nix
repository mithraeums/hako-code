{
  description = "hako, an agent for the terminal: one C file, libc and pthreads, curl at run time";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs = { self, nixpkgs }:
    let
      systems = [ "x86_64-linux" "aarch64-linux" "x86_64-darwin" "aarch64-darwin" ];
      forAll = f: nixpkgs.lib.genAttrs systems (system: f nixpkgs.legacyPackages.${system});
      # the version is hako.c's own (#define HAKO_VERSION, near the top)
      head = builtins.substring 0 8192 (builtins.readFile ./hako.c);
      lines = builtins.filter builtins.isString (builtins.split "\n" head);
      line = builtins.head (builtins.filter (l: builtins.match "#define HAKO_VERSION .*" l != null) lines);
      version = builtins.head (builtins.match "#define HAKO_VERSION \"([^\"]+)\".*" line);
    in {
      packages = forAll (pkgs: rec {
        hako = pkgs.stdenv.mkDerivation {
          pname = "hako";
          inherit version;
          src = self;
          nativeBuildInputs = [ pkgs.makeWrapper ];
          # studio is built in (hako --serve), from the hako_web.h this repo keeps
          # --version's build date: the commit's, not the store's fixed 1980
          preBuild = "export SOURCE_DATE_EPOCH=${toString (self.lastModified or 315532800)}";
          buildPhase = ''
            runHook preBuild
            $CC -O2 -Wall -DHAKO_EMBED_WEB hako.c -o hako -lpthread
            runHook postBuild
          '';
          installPhase = ''
            runHook preInstall
            install -Dm755 hako $out/bin/hako
            wrapProgram $out/bin/hako --prefix PATH : ${pkgs.lib.makeBinPath [ pkgs.curl ]}
            runHook postInstall
          '';
          doInstallCheck = true;
          installCheckPhase = "$out/bin/hako --version";
          meta = {
            description = "an agent for the terminal, with a studio for the browser and the phone";
            homepage = "https://mithraeum.studio";
            license = pkgs.lib.licenses.gpl3Plus;
            mainProgram = "hako";
            platforms = systems;
          };
        };
        default = hako;
      });

      apps = forAll (pkgs: {
        default = { type = "app"; program = "${self.packages.${pkgs.system}.hako}/bin/hako"; };
      });

      devShells = forAll (pkgs: {
        default = pkgs.mkShell { packages = [ pkgs.gnumake pkgs.curl pkgs.python3 ]; };
      });
    };
}
