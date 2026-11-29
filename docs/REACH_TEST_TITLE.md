# PS5-REACH-01B — Independent test application

Build with the qualified native SDK, RADV archive and runtime stage from REACH_NATIVE_STAGE.md:

```bash
export XBOX360PS5_REACH_TEST_TITLE=ON
export XBOX360PS5_VERSION_OVERRIDE=1.0.2-reach.01b
export PS5_PAYLOAD_SDK="$PWD/.deps/references/PS5_Vulkan/.deps/native/ps5-payload-sdk"
export PATH="$PWD/build/shader-tools/tools:$PATH"
bash tools/build-canary-game.sh
build/canary-game-reach/host/ps5-native-tool self --extract \
  --file build/native-runtime-stage/dist/PPSA50010/sce_module/libc.prx \
  --out build/canary-game-reach/libc.elf
python3 tools/package-reach-test.py --base /path/to/upstream/PPSA50011.zip --output /path/to/new-test.zip
python3 tools/deploy-reach-test.py --host CONSOLE_IP --package /path/to/new-test.zip --receipt /path/to/receipt.json
```

The build reuses existing core objects and writes a separate candidate output, preserving the original build. When the option is OFF the original identity is preserved. The deploy helper refuses any existing PPSA50012 in the homebrew, app and appmeta locations. It stages outside the scanner root, verifies all transferred files before publishing, preserves the upstream original and requests a normal ShadowMount scan. FTP may expose ELF projections: the upstream verifier checks headers and mapped/dynamic segment bytes and accepts only zeroed, unmapped metadata notes. The installer does not launch or uninstall anything.

## Isolation contract

- PPSA50012 / PS5X360-Reach; version 1.0.2-reach.01b; separate title metadata.
- PS5 writable root /download0/xbox360ps5-reach; visible saves/logs/achievement cache under /data/homebrew/PPSA50012. /app0-relative caches are title scoped.
- XAM launch-data path on PS5 uses the current Emulator storage_root; desktop retains relative launch_data.bin.
- Log stream TCP 9101; web settings 8368–8375. Shared /data/xbox360 remains a game-content search root. The existing allow_game_relative_writes default remains false.
- No game patches, original games, updater, SDK or binary files committed. The package reuses only the pinned official release assets and companion runtime.
- Do not run original tools/console.py update or download-logs.py against the test title; those helpers still target PPSA50011.

## Qualification and actual console evidence

29/29 Linux Python tests; 7/7 focused Windows tests; default/Reach C++ identity and translated-path checks passed. Updated Canary patch applies at original pin and reverse-checks the prepared tree. Native incremental build 29/29, verifier 11 sections and five disjoint mapped segments, relocation targets mapped. Original baseline SHA-256 b7684a6ba23e4735bba1ab6c735ea5be9e868a18c6593e1665deb55b95d1526b unchanged. Candidate eboot SHA-256 9e896d345c4a150ec2b17a671ffd47ad2553046d9e1b4e5d0f40ab9ed54791f2. Package SHA-256 88345926b956c33dfabfedc591a7b38ac56f76eb9222cce0ceb47e8b2a8255a6 (17,901,347 bytes). All 67 uploaded files verified. Original console executable and metadata SHA-256 before/after matched. ShadowMount 1.7beta12 registered PPSA50012 successfully; games/info installed=true, source_available=true, and both /user/app and /user/appmeta directories exist. Application not yet started. Do not equate registration with runtime validation.

The shared retail game directory contains a native XEX2 default.xex, SHA-256 18acc3406d8c7962d096e631a4e3ad184781a74f8279a82cb2d62cef810ce87c; title 4D53085B; entry 0x827E0BF0. M20, mainmenu, shared and campaign map files present (presence/size only; no full game data verification).

## First physical test

1. Open PS5X360-Reach (not PS5X360) from PS5 home. Wait for the library; select Halo Reach Gold. Leave all patches disabled.
2. Record whether launcher, game start, title screen and menus work. Select ONI: Sword Base (M20) if reachable; skip intro cutscene; verify player control, audio, and first combat.
3. If the title stops or hangs, preserve logs under /data/homebrew/PPSA50012/logs; boot log may be /app0/logs/boot.log or the isolated sandbox fallback. Collect TCP 9101 output and the relevant ShadowMount kernel-log snapshot, with secret metadata filtered before sharing.
4. To revert use the existing PS5X360 title. Do not replace its files. The experimental title can be retained for further qualification; removal is not necessary.

PS5 application runtime and gameplay remain untested. ShadowMount's documented API capabilities do not advertise a remote launch action, so physical launch from the home screen is the next hardware gate.
