# PS5X360-Reach reference build

Baseline: PS5X360 v1.0.2 (`0a178708ea2138413eea60eb7625496457455137`), Canary `b083312b8b18e07e6e410b82104191f126722794`. The upstream emulator patch is unchanged.

Linux x86-64 reference: Ubuntu 24.04, Clang/LLD 18, CMake, Ninja, Python 3, Git, glslangValidator and Vulkan, X11, SDL2, GTK and ALSA development libraries. See the upstream Canary Linux dependency list. Use `python3 tools/prepare_canary.py` then `JOBS=4 bash tools/build-reach-host.sh`. The helper builds the pinned SPIRV-Tools optimizer and disassembler (submodule `33e02568181e3312f49a3cf33df470bf96ef293a`, headers `2a611a970fdbc41ac2e3e328802aed9985352dca`) and reuses the build directories. Distribution packages are not fully version-locked; this is not a claim of byte-identical reproducibility.

Validated 2026-11-29: Linux release executable linked; `--help` exited 0. No game execution or performance qualification yet. Binary SHA-256: `4ed2f9afdd72aa0252f46026062ee7a7f59e4fc9cc7298047ca8b33cdda94714`.

Native PS5 references: PS5_Vulkan `3f3ee69607013b345d2baa6d6a37c86745649a08`, SDK `95c08f27386fc698f6bbe21dde3030140a41d10b`, Mesa `0b2d6d1a61d9bbf89cf8beb88a696144f67c61f8`. The original Castation runtime pin `94dfef79479266c66d51b2d57314557c606dc1ce` was not fetchable from its documented public remote. Native source build and deployment remain unqualified. No alternative runtime revision is silently substituted.
