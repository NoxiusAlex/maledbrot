{
  description = "OpenGL + SPIR-V embedded shaders dev shell";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
  };

  outputs = { self, nixpkgs }:
  let
    system = "x86_64-linux"; # если ARM — поменяй
    pkgs = import nixpkgs { inherit system; };
  in
  {
    devShells.${system}.default = pkgs.mkShell {
      packages = with pkgs; [
        # компилятор
        gcc

        # сборка
        cmake
        ninja
        pkg-config

        # OpenGL
        glfw
        mesa
        libGL
        libglvnd

        # SPIR-V
        glslang

        # GLAD generator deps
        python3
        python3Packages.jinja2
      ];

      shellHook = ''
        echo "OpenGL SPIR-V dev shell ready 🚀"
        echo "glslangValidator: $(which glslangValidator)"
      '';
    };
  };
}
